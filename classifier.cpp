#include "classifier.h"

#include "models.h"

#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace {

struct Term {
    QString text;
    int weight = 0;
};

QString normalizeForMatch(const QString &input)
{
    const QString folded = input.normalized(QString::NormalizationForm_KC).toLower();
    QString out;
    out.reserve(folded.size() + 2);
    bool pendingSpace = false;
    for (const QChar ch : folded) {
        const ushort u = ch.unicode();
        const bool keep = (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || ch == QLatin1Char('+')
            || ch == QLatin1Char('#') || (u >= 0x4E00 && u <= 0x9FFF);
        if (keep) {
            if (pendingSpace && !out.isEmpty())
                out.append(QLatin1Char(' '));
            pendingSpace = false;
            out.append(ch);
        } else {
            pendingSpace = true;
        }
    }
    return out.trimmed();
}

bool isAsciiWordChar(const QChar &ch)
{
    const ushort u = ch.unicode();
    return (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || ch == QLatin1Char('+') || ch == QLatin1Char('#')
        || (u >= 'A' && u <= 'Z');
}

bool containsTerm(const QString &text, const QString &term)
{
    if (text.isEmpty() || term.isEmpty())
        return false;
    int from = 0;
    while (true) {
        const int idx = text.indexOf(term, from);
        if (idx < 0)
            return false;
        const bool beforeOk = !isAsciiWordChar(term.front()) || idx == 0 || !isAsciiWordChar(text.at(idx - 1));
        const int end = idx + term.size();
        const bool afterOk = !isAsciiWordChar(term.back()) || end >= text.size() || !isAsciiWordChar(text.at(end));
        if (beforeOk && afterOk)
            return true;
        from = idx + 1;
    }
}

int scoreTerms(const QString &text, const QVector<Term> &terms, QString *topTerm = nullptr, int *topWeight = nullptr)
{
    int total = 0;
    int bestW = 0;
    QString best;
    for (const Term &t : terms) {
        if (containsTerm(text, t.text)) {
            total += t.weight;
            if (t.weight > bestW) {
                bestW = t.weight;
                best = t.text;
            }
        }
    }
    if (topTerm)
        *topTerm = best;
    if (topWeight)
        *topWeight = bestW;
    return total;
}

struct ConceptDef {
    QString id;
    QString label;
    QStringList aliases;
    QVector<Term> terms;
    bool subject = true;
};

enum class SiteRole {
    Internal,
    Bilibili,
    YouTube,
    VideoHard,
    Social,
    GameSite,
    Shopping,
    Search,
    StudyPlatform,
    SubjectPlatform,
    Reference,
    Generic
};

struct SiteInfo {
    SiteRole role = SiteRole::Generic;
    QString name;
    QStringList dominants;
    QString mismatchLabel;
};

struct SemanticScore {
    int pos = 0;
    int neg = 0;
    int other = 0;
    bool tokenHit = false;
    QString topNeg;
    QString topPosLabel;
    QString otherLabel;
    QString otherId;
};

GuardDecisionResult makeResult(GuardDecision d, const QString &category, const QString &reason)
{
    GuardDecisionResult r;
    r.decision = d;
    r.category = category;
    r.reason = reason;
    return r;
}

GuardDecisionResult relevant(const QString &category, const QString &reason)
{
    return makeResult(GuardDecision::Relevant, category, reason);
}
GuardDecisionResult neutral(const QString &category, const QString &reason)
{
    return makeResult(GuardDecision::Neutral, category, reason);
}
GuardDecisionResult distract(const QString &category, const QString &reason)
{
    return makeResult(GuardDecision::Distract, category, reason);
}
GuardDecisionResult ambiguous(const QString &category, const QString &reason)
{
    return makeResult(GuardDecision::Ambiguous, category, reason);
}
GuardDecisionResult otherSubject(const QString &category, const QString &reason,
                                 const QString &task, const QString &label)
{
    GuardDecisionResult r = makeResult(GuardDecision::OtherSubject, category, reason);
    r.suggestedTask = task;
    r.suggestedLabel = label;
    return r;
}

// 把内部学科概念映射成“切换用途”时使用的名称。
QString taskNameForConcept(const QString &id)
{
    if (id == QStringLiteral("math")) return QStringLiteral("学数学");
    if (id == QStringLiteral("english")) return QStringLiteral("学英语");
    if (id == QStringLiteral("programming")) return QStringLiteral("写代码");
    if (id == QStringLiteral("paper")) return QStringLiteral("读论文");
    if (id == QStringLiteral("reading")) return QStringLiteral("读书");
    if (id == QStringLiteral("writing")) return QStringLiteral("写作");
    if (id == QStringLiteral("science")) return QStringLiteral("学理工科");
    if (id == QStringLiteral("humanities")) return QStringLiteral("学人文社科");
    if (id == QStringLiteral("economics")) return QStringLiteral("学经济管理");
    if (id == QStringLiteral("arts")) return QStringLiteral("学设计艺术");
    if (id == QStringLiteral("language")) return QStringLiteral("学外语");
    if (id == QStringLiteral("career")) return QStringLiteral("准备求职");
    if (id == QStringLiteral("exam")) return QStringLiteral("备考");
    return QString();
}

bool hasOtherSubject(const SemanticScore &s)
{
    return s.other >= 3 && s.neg < 2 && !taskNameForConcept(s.otherId).isEmpty();
}

// 中文网页标题中常见的“疑似游戏/资源/下载站”弱信号。只用于触发一次用户确认，
// 不会直接判分心，避免把真正的学习资料/网盘页面误杀。
QStringList webSuspicionKeywords()
{
    static const QStringList list = {
        QStringLiteral("gamer520"), QStringLiteral("switch520"), QStringLiteral("switch游戏"),
        QStringLiteral("ns游戏"), QStringLiteral("switch资源"), QStringLiteral("switch下载"),
        QStringLiteral("游戏下载"), QStringLiteral("游戏资源"), QStringLiteral("单机游戏"),
        QStringLiteral("游戏库"), QStringLiteral("游戏大全"), QStringLiteral("游戏攻略"),
        QStringLiteral("破解版"), QStringLiteral("免安装"), QStringLiteral("绿色版"),
        QStringLiteral("修改器"), QStringLiteral("金手指"), QStringLiteral("汉化补丁"),
        QStringLiteral("游戏存档"), QStringLiteral("游戏模拟器"), QStringLiteral("nsz"),
        QStringLiteral("nsp"), QStringLiteral("xci"), QStringLiteral("cia"),
        QStringLiteral("塞尔达"), QStringLiteral("马里奥"), QStringLiteral("宝可梦"),
        QStringLiteral("动物森友会"), QStringLiteral("喷射战士"), QStringLiteral("火焰纹章")
    };
    return list;
}

QString suspicionHintForHost(const QString &host)
{
    const QString h = host.toLower();
    if (h.isEmpty())
        return QString();
    const QStringList labels = h.split(QRegularExpression(QStringLiteral("[.\\-_]")), Qt::SkipEmptyParts);
    static const QStringList prefixes = {
        QStringLiteral("game"), QStringLiteral("gamer"), QStringLiteral("games"),
        QStringLiteral("switch"), QStringLiteral("nsgame"), QStringLiteral("pcgame"),
        QStringLiteral("psgame"), QStringLiteral("emulator"), QStringLiteral("cheat"),
        QStringLiteral("crack"), QStringLiteral("warez"), QStringLiteral("xiazai"),
        QStringLiteral("downxia"), QStringLiteral("yxdown"), QStringLiteral("3dm"),
        QStringLiteral("ali213"), QStringLiteral("gamersky"), QStringLiteral("steamdb")
    };
    static const QStringList exactShort = {
        QStringLiteral("rom"), QStringLiteral("roms"), QStringLiteral("emu"),
        QStringLiteral("mod"), QStringLiteral("mods"), QStringLiteral("games")
    };
    for (const QString &label : labels) {
        if (label.size() < 2)
            continue;
        if (exactShort.contains(label))
            return QStringLiteral("游戏/模拟器资源类网站");
        for (const QString &p : prefixes) {
            if (label == p || label.startsWith(p))
                return QStringLiteral("游戏/下载资源类网站");
        }
    }
    return QString();
}

QString suspicionHintForText(const QString &text)
{
    const QString lower = text.toLower();
    if (lower.isEmpty())
        return QString();
    for (const QString &kw : webSuspicionKeywords()) {
        if (lower.contains(kw))
            return QStringLiteral("游戏/资源下载类内容");
    }
    return QString();
}

bool strongRelevant(const SemanticScore &s)
{
    // 自定义用途只靠名称命中时，若标题同时带有明确娱乐信号（如 vlog、电影解说），不能算相关。
    if (s.tokenHit)
        return s.neg < 2;
    return s.pos >= 3 && (s.neg == 0 || s.pos >= s.neg + 2);
}

struct AppRule {
    QString kind;
    QString label;
    QStringList capabilities;
    bool strong = false;
};

QStringList splitPipe(const char *text)
{
    QStringList out;
    const QString s = QString::fromUtf8(text);
    for (const QString &part : s.split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
        const QString n = normalizeForMatch(part);
        if (!n.isEmpty() && !out.contains(n))
            out << n;
    }
    return out;
}

QStringList splitRawPipe(const char *text)
{
    QStringList out;
    const QString s = QString::fromUtf8(text);
    for (const QString &part : s.split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
        const QString t = part.trimmed();
        if (!t.isEmpty() && !out.contains(t))
            out << t;
    }
    return out;
}

QVector<Term> expandGroups(std::initializer_list<std::pair<const char *, int>> groups)
{
    QVector<Term> out;
    QHash<QString, int> index;
    for (const auto &g : groups) {
        const QStringList phrases = splitPipe(g.first);
        for (const QString &phrase : phrases) {
            const auto it = index.constFind(phrase);
            if (it == index.constEnd()) {
                index.insert(phrase, out.size());
                out.append(Term{phrase, g.second});
            } else if (g.second > out[it.value()].weight) {
                out[it.value()].weight = g.second;
            }
        }
    }
    return out;
}

bool isDomainListed(const QString &host, const char *const *domains, int count)
{
    for (int i = 0; i < count; ++i) {
        if (NetUtil::hostMatches(host, QString::fromLatin1(domains[i])))
            return true;
    }
    return false;
}

const char *const kBilibiliDomains[] = {"bilibili.com", "bilibili.tv"};
const char *const kYoutubeDomains[] = {"youtube.com", "youtu.be"};

const char *const kHardVideoDomains[] = {
    "iqiyi.com", "youku.com", "v.qq.com", "video.qq.com", "mgtv.com", "pptv.com", "le.com",
    "netflix.com", "hulu.com", "disneyplus.com", "max.com", "primevideo.com", "twitch.tv",
    "huya.com", "douyu.com", "yy.com", "zhanqi.tv", "music.163.com", "y.qq.com", "kugou.com", "kuwo.cn"
};

const char *const kSocialDomains[] = {
    "weibo.com", "weibo.cn", "xiaohongshu.com", "douyin.com", "tiktok.com", "kuaishou.com",
    "instagram.com", "facebook.com", "x.com", "twitter.com", "reddit.com", "tieba.baidu.com",
    "discord.com", "telegram.org", "weixin.qq.com", "threads.net", "linkedin.com"
};

const char *const kGameSiteDomains[] = {
    "4399.com", "7k7k.com", "3dmgame.com", "gamersky.com", "17173.com", "miyoushe.com",
    "hoyolab.com", "steamcommunity.com", "store.steampowered.com", "epicgames.com", "wegame.com",
    "lol.qq.com", "yys.163.com", "taptap.cn", "taptap.com"
};

const char *const kShoppingDomains[] = {
    "taobao.com", "tmall.com", "jd.com", "pinduoduo.com", "yangkeduo.com", "xianyu.com",
    "1688.com", "amazon.com", "ebay.com", "temu.com", "shein.com", "vip.com", "suning.com",
    "dewu.com", "smzdm.com"
};

const char *const kSearchDomains[] = {
    "google.com", "bing.com", "baidu.com", "sogou.com", "so.com", "duckduckgo.com",
    "yandex.com", "search.yahoo.com", "ecosia.org", "startpage.com"
};

const char *const kStudyPlatformDomains[] = {
    "icourse163.org", "xuetangx.com", "coursera.org", "edx.org", "khanacademy.org",
    "udemy.com", "udacity.com", "zhihuishu.com", "chaoxing.com", "yuketang.cn",
    "cnmooc.org", "futurelearn.com", "open.163.com"
};

const char *const kReferenceDomains[] = {
    "zhihu.com", "wikipedia.org", "wikiwand.com", "baike.baidu.com", "baike.com",
    "douban.com", "pinterest.com"
};

struct SubjectPlatformRule {
    const char *domain;
    const char *name;
    const char *dominants; // "|" 分隔
    const char *label;
};

const SubjectPlatformRule kSubjectPlatforms[] = {
    {"github.com", "GitHub", "programming", "编程"},
    {"gitlab.com", "GitLab", "programming", "编程"},
    {"gitee.com", "Gitee", "programming", "编程"},
    {"stackoverflow.com", "Stack Overflow", "programming", "编程"},
    {"csdn.net", "CSDN", "programming", "编程"},
    {"leetcode.cn", "力扣", "programming", "编程"},
    {"leetcode.com", "LeetCode", "programming", "编程"},
    {"nowcoder.com", "牛客网", "programming|career", "编程/求职"},
    {"runoob.com", "菜鸟教程", "programming", "编程"},
    {"w3schools.com", "W3Schools", "programming", "编程"},
    {"developer.mozilla.org", "MDN", "programming", "编程"},
    {"doc.qt.io", "Qt 文档", "programming", "编程"},
    {"qt.io", "Qt", "programming", "编程"},
    {"godotengine.org", "Godot", "programming", "编程"},
    {"docs.godotengine.org", "Godot 文档", "programming", "编程"},
    {"unity.cn", "Unity 中文", "programming", "编程"},
    {"unity3d.com", "Unity", "programming", "编程"},
    {"docs.unity3d.com", "Unity 文档", "programming", "编程"},
    {"learn.microsoft.com", "Microsoft Learn", "programming", "编程"},
    {"docs.python.org", "Python 文档", "programming", "编程"},
    {"cppreference.com", "cppreference", "programming", "编程"},
    {"cnblogs.com", "博客园", "programming", "编程"},
    {"juejin.cn", "稀土掘金", "programming", "编程"},
    {"segmentfault.com", "SegmentFault", "programming", "编程"},
    {"codeforces.com", "Codeforces", "programming", "编程"},
    {"luogu.com.cn", "洛谷", "programming", "编程"},
    {"atcoder.jp", "AtCoder", "programming", "编程"},
    {"hackerrank.com", "HackerRank", "programming", "编程"},

    {"cnki.net", "中国知网", "paper", "论文"},
    {"wanfangdata.com.cn", "万方数据", "paper", "论文"},
    {"cqvip.com", "维普", "paper", "论文"},
    {"arxiv.org", "arXiv", "paper", "论文"},
    {"ieeexplore.ieee.org", "IEEE Xplore", "paper", "论文"},
    {"dl.acm.org", "ACM Digital Library", "paper", "论文"},
    {"link.springer.com", "Springer", "paper", "论文"},
    {"sciencedirect.com", "ScienceDirect", "paper", "论文"},
    {"researchgate.net", "ResearchGate", "paper", "论文"},
    {"semanticscholar.org", "Semantic Scholar", "paper", "论文"},
    {"webofscience.com", "Web of Science", "paper", "论文"},
    {"x-mol.com", "X-MOL", "paper", "论文"},
    {"paperswithcode.com", "Papers with Code", "paper|programming", "论文/编程"},

    {"duolingo.com", "多邻国", "english|language", "外语"},
    {"youdao.com", "有道", "english|language", "外语"},
    {"iciba.com", "金山词霸", "english|language", "外语"},

    {"desmos.com", "Desmos", "math", "数学"},
    {"geogebra.org", "GeoGebra", "math", "数学"},
    {"wolframalpha.com", "WolframAlpha", "math|science", "数学/科学"},
    {"symbolab.com", "Symbolab", "math", "数学"},
    {"mathway.com", "Mathway", "math", "数学"},

    {"dongao.com", "东奥会计在线", "economics", "经济/财会"},
    {"chinaacc.com", "中华会计网校", "economics", "经济/财会"},
    {"gaodun.com", "高顿", "economics", "经济/财会"},
    {"investopedia.com", "Investopedia", "economics", "经济/财会"},

    {"behance.net", "Behance", "arts", "设计/艺术"},
    {"zcool.com.cn", "站酷", "arts", "设计/艺术"},
    {"huaban.com", "花瓣", "arts", "设计/艺术"},
    {"dribbble.com", "Dribbble", "arts", "设计/艺术"},

    {"weread.qq.com", "微信读书", "reading", "阅读"},
    {"goodreads.com", "Goodreads", "reading", "阅读"},
};

QString conceptLabelById(const QVector<ConceptDef> &concepts, const QString &id)
{
    for (const ConceptDef &c : concepts) {
        if (c.id == id)
            return c.label;
    }
    return id;
}

} // namespace

bool TaskProfile::hasAnyConcept(const QStringList &ids) const
{
    for (const QString &id : ids) {
        if (concepts.contains(id))
            return true;
    }
    return false;
}

/* ========================================================================== */
/* NetUtil                                                                    */
/* ========================================================================== */

namespace NetUtil {

QString stripBrowserSuffix(const QString &windowTitle, const QString &processName)
{
    Q_UNUSED(processName);
    QString t = windowTitle;
    // 去掉零宽空格、BOM 等格式字符（Edge 标题里常夹着 U+200B / U+FEFF）。
    QString cleaned;
    cleaned.reserve(t.size());
    for (const QChar ch : t) {
        if (ch.category() == QChar::Other_Format)
            continue;
        cleaned.append(ch);
    }
    t = cleaned;
    // Edge/Chrome 会附带“和另外 N 个页面”“个人 / Profile 1”等窗口后缀，一并去掉。
    static const QRegularExpression re(
        QStringLiteral("(?:\\s*(?:和另外\\s*\\d+\\s*个(?:页面|标签页?)|and\\s+\\d+\\s+more\\s+pages?))?\\s*[-–—]\\s*"
                       "(?:(?:个人|工作|访客|guest|Profile\\s*\\d+|Person\\s*\\d+)\\s*[-–—]\\s*)?"
                       "(?:Microsoft\\s*Edge|Google\\s*Chrome|Mozilla\\s*Firefox|Brave|Opera|Vivaldi|Chromium|"
                       "360安全浏览器|360极速浏览器|QQ浏览器|搜狗浏览器|夸克|Arc)\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    t.remove(re);
    return t.trimmed();
}

QString inferHostFromTitle(const QString &pageTitle)
{
    const QString t = pageTitle.toLower();
    struct Marker {
        const char *needle;
        const char *host;
    };
    static const Marker markers[] = {
        {"哔哩哔哩", "bilibili.com"}, {"bilibili", "bilibili.com"},
        {"爱奇艺", "iqiyi.com"}, {"iqiyi", "iqiyi.com"},
        {"腾讯视频", "v.qq.com"}, {"优酷", "youku.com"}, {"芒果tv", "mgtv.com"},
        {"youtube", "youtube.com"}, {"netflix", "netflix.com"},
        {"微博", "weibo.com"}, {"小红书", "xiaohongshu.com"},
        {"知乎", "zhihu.com"}, {"豆瓣", "douban.com"},
        {"百度", "baidu.com"}, {"必应", "bing.com"}, {"bing", "bing.com"}, {"google", "google.com"},
        {"淘宝", "taobao.com"}, {"天猫", "taobao.com"}, {"京东", "jd.com"}, {"拼多多", "pinduoduo.com"},
        {"抖音", "douyin.com"}, {"快手", "kuaishou.com"}, {"斗鱼", "douyu.com"}, {"虎牙", "huya.com"},
        {"网易云音乐", "music.163.com"}, {"qq音乐", "y.qq.com"},
        {"github", "github.com"}, {"csdn", "csdn.net"}, {"知网", "cnki.net"},
        {"中国大学mooc", "icourse163.org"}, {"学习通", "chaoxing.com"}, {"超星", "chaoxing.com"},
        {"多邻国", "duolingo.com"}, {"有道", "youdao.com"}, {"微信读书", "weread.qq.com"},
    };
    for (const Marker &m : markers) {
        if (t.contains(QString::fromUtf8(m.needle)))
            return QString::fromLatin1(m.host);
    }
    return QString();
}

bool parseUrl(const QString &raw, QString *host, QString *path, QString *query)
{
    if (host) host->clear();
    if (path) path->clear();
    if (query) query->clear();

    QString s = raw.trimmed();
    if (s.isEmpty())
        return false;
    if (s.startsWith(QStringLiteral("//")))
        s.prepend(QStringLiteral("https:"));
    static const QRegularExpression schemeRe(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.\\-]*://"));
    if (!schemeRe.match(s).hasMatch())
        s.prepend(QStringLiteral("https://"));

    QUrl url(s, QUrl::TolerantMode);
    if (!url.isValid() || url.host().isEmpty()) {
        url = QUrl(s, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty())
            return false;
    }

    QString h = url.host().toLower();
    while (h.endsWith(QLatin1Char('.')))
        h.chop(1);
    if (h.isEmpty())
        return false;
    if (host) *host = h;
    if (path) *path = url.path(QUrl::FullyDecoded);

    QString q;
    const QUrlQuery uq(url);
    static const QSet<QString> keys = {
        QStringLiteral("q"), QStringLiteral("query"), QStringLiteral("keyword"), QStringLiteral("kw"),
        QStringLiteral("wd"), QStringLiteral("word"), QStringLiteral("search_query"), QStringLiteral("search"),
        QStringLiteral("k"), QStringLiteral("text"), QStringLiteral("w")
    };
    const auto items = uq.queryItems(QUrl::FullyDecoded);
    for (const auto &item : items) {
        if (keys.contains(item.first.toLower()) && !item.second.trimmed().isEmpty()) {
            q = item.second.trimmed();
            break;
        }
    }
    if (query) *query = q;
    return true;
}

bool hostMatches(const QString &host, const QString &domain)
{
    QString h = host.toLower();
    QString d = domain.toLower();
    while (h.startsWith(QStringLiteral("www.")) || h.startsWith(QStringLiteral("m.")))
        h = h.mid(h.indexOf(QLatin1Char('.')) + 1);
    while (d.startsWith(QStringLiteral("www.")))
        d = d.mid(4);
    return h == d || h.endsWith(QLatin1Char('.') + d);
}

QString urlDecodedPath(const QString &path)
{
    QString s = QUrl::fromPercentEncoding(path.toUtf8());
    s.replace(QLatin1Char('/'), QLatin1Char(' '));
    s.replace(QLatin1Char('-'), QLatin1Char(' '));
    s.replace(QLatin1Char('_'), QLatin1Char(' '));
    s.replace(QLatin1Char('.'), QLatin1Char(' '));
    return s.simplified();
}

QString siteDisplayName(const QString &host)
{
    const QString h = host.toLower();
    if (hostMatches(h, QStringLiteral("bilibili.com")) || hostMatches(h, QStringLiteral("bilibili.tv")))
        return QStringLiteral("哔哩哔哩");
    if (hostMatches(h, QStringLiteral("youtube.com")) || hostMatches(h, QStringLiteral("youtu.be")))
        return QStringLiteral("YouTube");
    if (hostMatches(h, QStringLiteral("iqiyi.com"))) return QStringLiteral("爱奇艺");
    if (hostMatches(h, QStringLiteral("youku.com"))) return QStringLiteral("优酷");
    if (hostMatches(h, QStringLiteral("v.qq.com")) || hostMatches(h, QStringLiteral("video.qq.com"))) return QStringLiteral("腾讯视频");
    if (hostMatches(h, QStringLiteral("mgtv.com"))) return QStringLiteral("芒果TV");
    if (hostMatches(h, QStringLiteral("douyin.com"))) return QStringLiteral("抖音");
    if (hostMatches(h, QStringLiteral("xiaohongshu.com"))) return QStringLiteral("小红书");
    if (hostMatches(h, QStringLiteral("weibo.com"))) return QStringLiteral("微博");
    if (hostMatches(h, QStringLiteral("zhihu.com"))) return QStringLiteral("知乎");
    if (hostMatches(h, QStringLiteral("douban.com"))) return QStringLiteral("豆瓣");
    if (hostMatches(h, QStringLiteral("google.com"))) return QStringLiteral("Google");
    if (hostMatches(h, QStringLiteral("bing.com"))) return QStringLiteral("必应");
    if (hostMatches(h, QStringLiteral("baidu.com"))) return QStringLiteral("百度");
    if (hostMatches(h, QStringLiteral("taobao.com"))) return QStringLiteral("淘宝");
    if (hostMatches(h, QStringLiteral("jd.com"))) return QStringLiteral("京东");
    if (hostMatches(h, QStringLiteral("github.com"))) return QStringLiteral("GitHub");
    if (hostMatches(h, QStringLiteral("cnki.net"))) return QStringLiteral("中国知网");
    if (hostMatches(h, QStringLiteral("icourse163.org"))) return QStringLiteral("中国大学MOOC");
    return h;
}

} // namespace NetUtil

/* ========================================================================== */
/* OfflineClassifier::Impl                                                    */
/* ========================================================================== */

struct OfflineClassifier::Impl {
    QVector<ConceptDef> concepts;
    QHash<QString, int> conceptIndex;
    QVector<Term> negativeTerms;
    QHash<QString, AppRule> apps;
    QSet<QString> browsers;
    QSet<QString> systemProcs;
    QSet<QString> gameLaunchers;
    QSet<QString> protectedProcs;
    QStringList trustedRules;
    QStringList blockedRules;
    QStringList sessionSignatures;
    QStringList sessionProcs;
    QStringList sessionRejectedSignatures;
    QStringList sessionRejectedProcs;

    Impl()
    {
        buildConcepts();
        buildNegativeTerms();
        buildApps();
        buildStaticSets();
    }

    void addConcept(const char *id, const char *label, const char *aliases,
                    std::initializer_list<std::pair<const char *, int>> groups, bool subject = true)
    {
        ConceptDef c;
        c.id = QString::fromLatin1(id);
        c.label = QString::fromUtf8(label);
        c.aliases = splitPipe(aliases);
        c.terms = expandGroups(groups);
        c.subject = subject;
        conceptIndex.insert(c.id, concepts.size());
        concepts.append(c);
    }

    void buildConcepts()
    {
        addConcept("general", "学习",
            "学习|自习|专注|写作业|作业|刷题|预习|自学|study|focus|homework|学习时间|自习室",
            {
                {"教程|课程|网课|公开课|精品课|课堂|讲课|精讲|教学|教学视频|入门教程|系列教程|第一讲|第1讲|第二章|第2讲|考点|真题|习题|题解|知识点|课程设计|lecture|course|tutorial|lesson|learning|mooc|masterclass|速成|零基础|系统课|训练营|训练课|精读|带学|伴学|学习方法|科普", 3},
                {"学习|讲解|教学|入门|复习|预习|笔记|练习|作业|考试|解析|教材", 2},
            }, false);

        addConcept("exam", "备考",
            "考研|高考|中考|期末|期中|考试|复习|备考|冲刺|模考|联考|专升本|考证|考公|法考|教资|复试|调剂|保研",
            {
                {"考研|高考|中考|期末|期中|考试|真题|考点|考纲|大纲|押题|冲刺|模拟卷|模考|历年|错题|复试|调剂|保研|专升本|教资|考公|法考|联考|分班考|学业水平|复习|备考|题库|刷题", 3},
            }, false);

        addConcept("math", "数学",
            "数学|高数|高等数学|微积分|线性代数|线代|概率论|数理统计|离散数学|数学分析|解析几何|微分方程|数学建模|数值分析|复变函数|泛函分析|抽象代数|运筹学|数论|拓扑学|概率|统计|calculus|algebra|geometry|mathematics|math|maths|数一|数二|数三",
            {
                {"数学|高数|高等数学|微积分|线性代数|线代|概率论|数理统计|离散数学|数学分析|数学建模|数值分析|复变函数|泛函分析|抽象代数|运筹学|数论|拓扑学|解析几何|微分方程|常微分|偏微分|实变函数|数学题|数学竞赛|高数叔|宋浩|张宇|汤家凤|武忠祥|李永乐|3blue1brown|calculus|linear algebra|differential equation|mathematics|math|maths|algebra|geometry|trigonometry", 3},
                {"定理|公式|证明|方程|方程组|不等式|数列|三角函数|圆锥曲线|函数|几何|代数|概率|统计|矩阵|行列式|特征值|向量|向量空间|极限|导数|微分|积分|级数|收敛|连续|可导|期望|方差|分布|曲线|曲面|数理|引理|推论|习题|刷题|真题", 2},
            });

        addConcept("english", "英语",
            "英语|英文|四六级|四级|六级|cet|雅思|托福|ielts|toefl|背单词|单词|词汇|口语|听力|语法|新概念|商务英语|专四|专八|英语专业|考研英语|高考英语|english",
            {
                {"英语|英文|四六级|四级|六级|cet|cet4|cet6|雅思|托福|ielts|toefl|考研英语|高考英语|单词|词汇|背单词|记单词|口语|听力|语法|音标|时态|从句|短语|词组|新概念|经济学人|外刊|专四|专八|英语作文|英语翻译|英汉|汉英|双语|英语听力|英语口语|英语阅读|英语写作|商务英语|日常英语|旅游英语|零基础英语|恋练有词|红宝书|百词斩|墨墨背单词|不背单词|english|grammar|vocabulary|phonics|bbc learning english|voa|ted talks|speaking|listening", 3},
                {"翻译|阅读理解|完形填空|写作|阅读|美文|朗读|跟读|发音|句型|同义替换|长难句|语法填空|短文改错|听力理解|情景对话|商务口语", 2},
            });

        addConcept("programming", "编程",
            "编程|写代码|代码|开发|程序|算法|数据结构|c++|c#|java|python|qt|godot|unity|前端|后端|全栈|刷题|leetcode|力扣|操作系统|计算机网络|数据库|软件工程|计算机|linux|git|蓝桥杯|项目实战|服务端|游戏开发|写程序|软件开发|测试开发|嵌入式|单片机|ros",
            {
                {"编程|代码|程序员|算法|数据结构|计算机网络|操作系统|软件工程|编译原理|设计模式|前端|后端|全栈|c语言|c++|c#|cpp|java|python|javascript|typescript|golang|rust|kotlin|swift|qt|godot|unity|unreal|linux|git|github|leetcode|力扣|刷题|蓝桥杯|源码|编程题|算法题|后端开发|前端开发|游戏开发|服务端|数据库|mysql|redis|docker|kubernetes|k8s|spring|springboot|多线程|并发|分布式|微服务|网络编程|socket|epoll|指针|链表|二叉树|递归|动态规划|排序算法|调试|debug|bug|ide|vscode|visual studio|clion|pycharm|qt creator|api|sdk|嵌入式|单片机|ros|机器人|人工智能|机器学习|深度学习|神经网络|大模型|llm|pytorch|tensorflow", 3},
                {"项目实战|实战教程|手写|架构|框架|源码解析|配置|部署|项目|课程设计|开发工具|编程语言|计算机组成|计算机基础|408|面经|八股", 2},
            });

        addConcept("paper", "论文",
            "论文|文献|科研|读论文|写论文|论文写作|毕业设计|毕设|开题|综述|学术|paper|thesis|research",
            {
                {"论文|文献|科研|综述|开题|答辩|毕业设计|毕设|参考文献|文献综述|论文写作|论文查重|学位论文|期刊|影响因子|审稿|投稿|研究设计|研究方法|实证研究|数据分析|问卷|访谈|扎根理论|案例研究|arxiv|cnki|知网|万方|维普|sci|ei|ieee|acm|springer|sciencedirect|research paper|literature review|systematic review|paper|thesis|dissertation|manuscript|citation", 3},
                {"学术|研究|摘要|引言|假设|变量|实验设计|实验|模型|样本|信度|效度", 2},
            });

        addConcept("reading", "阅读",
            "阅读|读书|看书|名著|书评|读书笔记|电子书|微信读书|read|reading",
            {
                {"阅读|读书|看书|名著|书评|读书笔记|读后感|书籍|电子书|微信读书|豆瓣读书|世界名著|经典名著|章节|book|reading|novel|literature", 3},
                {"小说|文学|散文|诗歌|人物|情节|主题|作者|传记", 2},
            });

        addConcept("writing", "写作",
            "写作|写作文|作文|文案|写文章|文章|议论文|记叙文|申论|日记|周记|写日记|公文写作|新闻稿|essay|writing|composition",
            {
                {"写作|写作文|作文|文案|写文章|议论文|记叙文|申论|日记|周记|读后感|读书笔记|公文写作|新闻稿|写作技巧|写作练习|雅思写作|托福写作|essay|writing|composition|文案策划|写小说|编剧", 3},
                {"文章|提纲|草稿|修辞|字数|段落|开头|结尾|素材|叙述|描写|论证", 2},
            });

        addConcept("science", "理工科",
            "物理|化学|生物|地理|科学|天文|医学|药学|护理|解剖|生理|病理|电路|力学|电磁学|热力学|量子|有机化学|无机化学|生物化学|physics|chemistry|biology|science|medicine",
            {
                {"物理|化学|生物|地理|天文|医学|药学|护理|解剖|生理|病理|药理|电路|力学|电磁学|热力学|光学|量子力学|相对论|有机化学|无机化学|分析化学|生物化学|分子生物学|细胞|基因|遗传|生态|牛顿|麦克斯韦|薛定谔|元素周期表|化学反应|物理题|化学题|生物题|物理竞赛|physics|chemistry|biology|anatomy|circuit|mechanics|quantum|molecule|genetics|astronomy", 3},
                {"实验|科学|组织|能量|运动|定律|公式|模型|结构|反应|代谢|神经|免疫|微生物", 2},
            });

        addConcept("humanities", "人文社科",
            "历史|政治|哲学|法律|法学|心理|心理学|社会学|文学|汉语言|新闻传播|新传|马原|毛概|思修|史纲|法理学|宪法|民法|刑法|行政法|社会调查|人类学|考古|历史学|history|politics|philosophy|law|psychology|sociology|literature",
            {
                {"历史|历史学|中国古代史|世界史|近代史|政治|政治学|哲学|西方哲学|中国哲学|法律|法学|法理学|宪法|民法|刑法|行政法|诉讼法|法考|心理学|社会学|人类学|考古|文学|汉语言|新闻传播|马克思主义|马原|毛概|思修|史纲|公考|行测|申论|history|politics|philosophy|law|psychology|sociology|anthropology|literature", 3},
                {"思想家|理论|主义|制度|政策|文化|社会|批判|伦理|逻辑|美学|宗教|史料|文献|案例|法条|权利|义务|政府", 2},
            });

        addConcept("economics", "经济管理",
            "经济|金融|会计|财务|审计|注会|cpa|cfa|初级会计|中级会计|经济学|金融学|会计学|管理学|市场营销|工商管理|人力资源|economics|finance|accounting|marketing|management|audit|investment",
            {
                {"经济学|微观经济|宏观经济|计量经济|金融|金融学|会计|会计学|财务|财务管理|审计|注会|cpa|cfa|初级会计|中级会计|管理学|市场营销|工商管理|人力资源|商业分析|国际贸易|货币|银行|证券|投资|公司理财|财务报表|资产负债表|利润表|现金流量表|gdp|通货膨胀|货币政策|财政政策|供给|需求|均衡|消费者行为|组织行为|战略管理|economics|finance|accounting|marketing|management|audit|investment|macroeconomics|microeconomics", 3},
                {"市场|企业|成本|利润|定价|竞争|战略|领导力|供应链|运营|估值|风险|回报|资产|负债|收入|支出|预算|税收|贸易|产业|商业", 2},
            });

        addConcept("arts", "设计艺术",
            "画画|绘画|设计|手绘|素描|速写|ps|photoshop|摄影|剪辑|视频剪辑|音乐|乐理|钢琴|吉他|小提琴|练琴|乐器|作曲|编曲|美术|作品集|ui|ux|交互|ppt|幻灯片|演示文稿|动画|blender|手工|书法",
            {
                {"绘画|画画|素描|速写|色彩|手绘|插画|平面设计|建筑设计|室内设计|ui设计|ux|交互设计|作品集|photoshop|illustrator|figma|blender|maya|c4d|摄影|构图|光影|调色|视频剪辑|剪辑|后期|特效|动画|分镜|音乐|乐理|视唱练耳|钢琴|吉他|小提琴|练琴|指法|和弦|曲式|作曲|编曲|混音|录音|美术|艺术|美术史|设计史|ppt|幻灯片|演示文稿|书法|手工|drawing|sketching|painting|design|photography|editing|music theory|piano|guitar|composition|mixing|illustration|animation", 3},
                {"设计|创意|审美|排版|配色|字体|版式|镜头|拍摄|作品|创作|演奏|乐器|节奏|旋律|伴奏|谱|logo|海报|ui|ux|产品设计|工业设计", 2},
            });

        addConcept("language", "外语",
            "日语|法语|德语|西班牙语|韩语|俄语|意大利语|葡萄牙语|阿拉伯语|小语种|多邻国|japanese|french|german|spanish|korean|russian|italian|language",
            {
                {"日语|法语|德语|西班牙语|韩语|俄语|意大利语|葡萄牙语|阿拉伯语|小语种|五十音|假名|标准日本语|新标日|jlpt|topik|delf|daf|tcf|goethe|日语语法|日语单词|法语语法|德语语法|韩语语法|韩语单词|西语|japanese|french|german|spanish|korean|russian|italian|language learning", 3},
                {"单词|词汇|语法|发音|音标|口语|听力|阅读|写作|翻译|作文|句型|课文|基础|入门|教程", 2},
            });

        addConcept("career", "求职",
            "面试|求职|简历|校招|秋招|春招|笔试|offer|八股|软考|pmp|项目管理|求职面试|找工作|跳槽|interview|resume",
            {
                {"面试|求职|简历|校招|秋招|春招|笔试|offer|八股|软考|pmp|项目管理|interview|resume|求职面试|找工作|跳槽|行为面试|技术面试|hr面|群面|无领导小组|自我介绍|职业规划|薪资谈判|三方协议|签约|offer选择|系统设计|system design|coding interview|behavioral interview", 3},
                {"岗位|招聘|职业|公司|项目经历|star法则|模拟面试|复盘|内推|背调", 2},
            });
    }

    void buildNegativeTerms()
    {
        negativeTerms = expandGroups({
            {"电影|电视剧|综艺|动漫|番剧|追剧|美剧|韩剧|日剧|泰剧|国产剧|短剧|爽剧|甜宠|悬疑剧|恐怖片|喜剧片|爱情片|动作片|科幻片|动画片|预告片|电影解说|影视解说|剧集|独播|热播|花絮|名场面|鬼畜|沙雕|整活|吃播|搞笑|娱乐|八卦|明星|演唱会|相声|小品|脱口秀|游戏实况|游戏视频|游戏攻略|游戏|手游|端游|网游|页游|开黑|上分|抽卡|王者荣耀|英雄联盟|原神|崩坏|星穹铁道|鸣潮|绝区零|和平精英|吃鸡|蛋仔派对|csgo|无畏契约|永劫无间|黑神话|直播|美女|擦边|网恋|相亲|婚礼|vlog|开箱|好物|种草|穿搭|美妆|护肤|减肥|movie|movies|film|films|trailer|gameplay|gaming|funny|comedy|meme|memes|prank|reaction|anime|cartoon|netflix|song|songs|dance|shorts|livestream|highlights", 3},
            {"音乐|mv|歌曲|翻唱|舞蹈|街舞|宅舞|颜值|爱豆|偶像|粉丝|弹幕|吐槽|锐评|整蛊|挑战|盲盒|手办|二次元|漫画|剧场版|大电影|赛事|nba|世界杯|足球|篮球|钓鱼|露营|旅游|酒店|美食|探店|做饭|菜谱|旅游攻略|民宿|music video|travel|food|cooking|makeup|fashion|beauty|fitness", 2},
        });
    }

    void addApp(const char *exes, const char *kind, const char *label, const char *caps = "", bool strong = false)
    {
        const QStringList list = splitRawPipe(exes);
        const QStringList capList = caps && *caps ? splitRawPipe(caps) : QStringList();
        for (const QString &exe : list) {
            const QString key = exe.toLower();
            apps.insert(key, AppRule{QString::fromLatin1(kind), QString::fromUtf8(label), capList, strong});
        }
    }

    void buildApps()
    {
        addApp("steam.exe|steamwebhelper.exe|epicgameslauncher.exe|wegame.exe|battle.net.exe|battlenet.exe|origin.exe|eaapp.exe|ubisoftconnect.exe|upc.exe|riotclientservices.exe|riotclientux.exe|leagueclient.exe|leagueclientux.exe|league of legends.exe|valorant.exe|valorant-win64-shipping.exe|cs2.exe|csgo.exe|dota2.exe|pubg.exe|tslgame.exe|minecraft.exe|minecraftlauncher.exe|hmcl.exe|pcl2.exe|genshinimpact.exe|yuanshen.exe|starrail.exe|zenlesszonezero.exe|client-win64-shipping.exe|wutheringwaves.exe|naraka.exe|narakabladepoint.exe|overwatch.exe|apexlegends.exe|r5apex.exe|gta5.exe|rdr2.exe|cyberpunk2077.exe|eldenring.exe|sekiro.exe|blackmythwukong.exe|b1-win64-shipping.exe|thefinals.exe|destiny2.exe|warframe.x64.exe|crossfire.exe|qqgame.exe|sgame.exe",
               "game", "游戏/游戏平台");

        addApp("qyclient.exe|qyplayer.exe|iqiyi.exe|qyclientworker.exe|youkuclient.exe|youkumediacenter.exe|qqlive.exe|qqliverender.exe|txplayer.exe|tencentvideo.exe|mgtv.exe|mgtvapp.exe|mgwindow.exe|bilibili.exe|bilibilivideo.exe|douyin.exe|kuaishou.exe|kwai.exe|huya.exe|huyaplayer.exe|douyu.exe|douyuclear.exe|pptv.exe|letv.exe|potplayer.exe|potplayermini.exe|potplayermini64.exe|vlc.exe|mpc-hc.exe|mpc-hc64.exe|mpv.exe|kmplayer.exe|qqplayer.exe|stormplayer.exe|cloudmusic.exe|qqmusic.exe|kugou.exe|kuwo.exe|spotify.exe",
               "video", "影音应用");

        addApp("weixin.exe|wechat.exe|qq.exe|tim.exe|telegram.exe|discord.exe|weibo.exe|xiaohongshu.exe|tiktok.exe|whatsapp.exe|line.exe",
               "social", "社交应用");

        addApp("code.exe|code - insiders.exe|cursor.exe|windsurf.exe|devenv.exe|pycharm64.exe|idea64.exe|clion64.exe|goland64.exe|webstorm64.exe|rider64.exe|studio64.exe|androidstudio64.exe|qtcreator.exe|blender.exe",
               "productivity", "编程/设计工具", "programming|arts", true);
        addApp("godot.exe|unity.exe", "productivity", "编程/游戏引擎", "programming", true);
        addApp("photoshop.exe|illustrator.exe|afterfx.exe|adobe premiere pro.exe|adobe media encoder.exe|adobe animate.exe|dreamweaver.exe|figma.exe|krita.exe|sai2.exe|clipstudiopaint.exe|coreldrw.exe|resolve.exe",
               "productivity", "设计/剪辑工具", "arts", true);
        addApp("matlab.exe|rstudio.exe", "productivity", "理工工具", "programming|math|science", false);
        addApp("mathematica.exe|wolframnb.exe", "productivity", "数学工具", "math|science", false);
        addApp("texstudio.exe|texworks.exe|winEdt.exe", "productivity", "论文写作工具", "paper|math|writing", false);

        addApp("winword.exe|wps.exe|typora.exe|notion.exe|obsidian.exe|onenote.exe|powerpnt.exe|wpp.exe",
               "productivity", "文档/笔记工具", "writing|reading|paper", false);
        addApp("excel.exe|et.exe", "productivity", "表格工具", "economics|writing", false);
        addApp("acrobat.exe|acrord32.exe|sumatrapdf.exe|foxitpdfreader.exe|foxitreader.exe",
               "productivity", "PDF 阅读器", "reading|paper", false);
        addApp("zotero.exe|mendeley.exe", "productivity", "文献管理工具", "paper|reading", false);
        addApp("anki.exe", "productivity", "记忆卡片", "general|english|language|exam", false);
        addApp("xmind.exe", "productivity", "思维导图", "general|reading|writing|paper", false);
        addApp("windowsterminal.exe|powershell.exe|pwsh.exe|cmd.exe|conhost.exe",
               "productivity", "终端", "programming", false);
        addApp("notepad.exe", "productivity", "记事本", "", false);
    }

    void buildStaticSets()
    {
        const QStringList browserList = {
            "chrome.exe", "msedge.exe", "firefox.exe", "brave.exe", "opera.exe", "vivaldi.exe",
            "chromium.exe", "arc.exe", "waterfox.exe", "librewolf.exe", "floorp.exe",
            "360se.exe", "360chrome.exe", "360chromex.exe", "qqbrowser.exe", "sogouexplorer.exe",
            "2345explorer.exe", "liebao.exe", "quarkpc.exe", "quark.exe", "ucbrowser.exe",
            "maxthon.exe", "theworld.exe", "avastbrowser.exe", "torch.exe"
        };
        for (const QString &b : browserList)
            browsers.insert(b);

        const QStringList systemList = {
            "explorer.exe", "searchhost.exe", "shellexperiencehost.exe", "startmenuexperiencehost.exe",
            "lockapp.exe", "applicationframehost.exe", "systemsettings.exe", "sihost.exe",
            "textinputhost.exe", "taskmgr.exe", "dwm.exe", "csrss.exe", "winlogon.exe", "wininit.exe",
            "services.exe", "lsass.exe", "smss.exe", "svchost.exe", "system", "registry",
            "fontdrvhost.exe", "ctfmon.exe", "taskhostw.exe", "searchapp.exe", "peopleexperiencehost.exe",
            "screensketching.exe", "snippingtool.exe", "tomatoalarm.exe"
        };
        for (const QString &s : systemList)
            systemProcs.insert(s);

        const QStringList launcherList = {
            "steam.exe", "epicgameslauncher.exe", "wegame.exe", "battle.net.exe", "battlenet.exe",
            "origin.exe", "eaapp.exe", "ubisoftconnect.exe", "upc.exe", "riotclientservices.exe"
        };
        for (const QString &l : launcherList)
            gameLaunchers.insert(l);

        const QStringList protectList = {
            "explorer.exe", "dwm.exe", "csrss.exe", "winlogon.exe", "wininit.exe", "services.exe",
            "lsass.exe", "smss.exe", "svchost.exe", "system", "registry", "fontdrvhost.exe",
            "ctfmon.exe", "sihost.exe", "taskhostw.exe", "startmenuexperiencehost.exe",
            "shellexperiencehost.exe", "searchhost.exe", "applicationframehost.exe",
            "textinputhost.exe", "tomatoalarm.exe"
        };
        for (const QString &p : protectList)
            protectedProcs.insert(p);
    }

    static QString cleanRule(const QString &raw)
    {
        QString r = raw.trimmed().toLower();
        if (r.contains(QStringLiteral("://"))) {
            r = r.mid(r.indexOf(QStringLiteral("://")) + 3);
            const int slash = r.indexOf(QLatin1Char('/'));
            if (slash >= 0)
                r = r.left(slash);
        }
        while (r.startsWith(QStringLiteral("*.")))
            r = r.mid(2);
        if (r.startsWith(QStringLiteral("www.")))
            r = r.mid(4);
        return r.trimmed();
    }

    static bool ruleMatchesProcess(const QString &rule, const QString &proc)
    {
        if (rule.isEmpty() || proc.isEmpty())
            return false;
        const QString p = proc.toLower();
        if (rule.contains(QLatin1Char('/')) || rule.contains(QLatin1Char('\\'))) {
            const QString base = rule.mid(qMax(rule.lastIndexOf(QLatin1Char('/')), rule.lastIndexOf(QLatin1Char('\\'))) + 1);
            return base == p;
        }
        return p == rule || p == rule + QStringLiteral(".exe");
    }

    static bool ruleMatchesHost(const QString &rule, const QString &host)
    {
        if (rule.isEmpty() || host.isEmpty())
            return false;
        if (rule.endsWith(QStringLiteral(".exe")))
            return false;
        return NetUtil::hostMatches(host, rule);
    }

    bool matchesAnyRule(const QStringList &rules, const QString &proc, const QString &host) const
    {
        for (const QString &raw : rules) {
            const QString rule = cleanRule(raw);
            if (rule.isEmpty())
                continue;
            if (ruleMatchesProcess(rule, proc) || ruleMatchesHost(rule, host))
                return true;
        }
        return false;
    }

    bool matchesSessionList(const ForegroundInfo &fg, const QStringList &procs,
                            const QStringList &signatures) const
    {
        const QString proc = fg.processName.toLower();
        if (procs.contains(proc))
            return true;
        if (fg.isBrowser || !fg.host.isEmpty()) {
            const QString page = normalizeForMatch(fg.pageTitle.isEmpty() ? NetUtil::stripBrowserSuffix(fg.windowTitle, proc) : fg.pageTitle);
            // 记录签名时保留了 www. 和原始标点，这里用同一套归一化规则比较，避免“信任当前页”不生效。
            for (const QString &raw : signatures) {
                const int bar = raw.indexOf(QLatin1Char('|'));
                if (bar < 0)
                    continue;
                QString h = raw.left(bar).trimmed().toLower();
                while (h.startsWith(QStringLiteral("www.")))
                    h = h.mid(4);
                if (h == fg.host && normalizeForMatch(raw.mid(bar + 1)) == page)
                    return true;
            }
        }
        return false;
    }

    bool matchesSessionTrust(const ForegroundInfo &fg) const
    {
        return matchesSessionList(fg, sessionProcs, sessionSignatures);
    }

    bool matchesSessionReject(const ForegroundInfo &fg) const
    {
        return matchesSessionList(fg, sessionRejectedProcs, sessionRejectedSignatures);
    }

    TaskProfile buildProfile(const QString &taskName) const
    {
        TaskProfile p;
        p.name = Model::normalizeTaskName(taskName);
        p.normalized = normalizeForMatch(p.name);

        QSet<QString> specific;
        bool generalMatched = false;
        bool examMatched = false;

        for (const ConceptDef &c : concepts) {
            bool hit = false;
            for (const QString &alias : c.aliases) {
                if (containsTerm(p.normalized, alias)) {
                    hit = true;
                    break;
                }
            }
            if (!hit)
                continue;
            if (c.id == QStringLiteral("general"))
                generalMatched = true;
            else if (c.id == QStringLiteral("exam"))
                examMatched = true;
            else
                specific.insert(c.id);
        }

        if (!specific.isEmpty()) {
            // 保持概念定义顺序，结果稳定。
            for (const ConceptDef &c : concepts) {
                if (specific.contains(c.id))
                    p.concepts << c.id;
            }
            if (examMatched && !p.concepts.contains(QStringLiteral("exam")))
                p.concepts << QStringLiteral("exam");
            p.hasBuiltInConcept = true;
        } else if (examMatched) {
            p.isGeneral = true;
            p.hasBuiltInConcept = true;
            p.concepts << QStringLiteral("general") << QStringLiteral("exam");
        } else if (generalMatched) {
            p.isGeneral = true;
            p.hasBuiltInConcept = true;
            p.concepts << QStringLiteral("general");
        } else {
            p.hasBuiltInConcept = false;
            p.customTokens = buildCustomTokens(p.name);
            if (p.customTokens.isEmpty())
                p.customTokens << p.normalized;
        }
        return p;
    }

    QStringList buildCustomTokens(const QString &name) const
    {
        static const QStringList verbs = {
            QStringLiteral("学习"), QStringLiteral("学"), QStringLiteral("练习"), QStringLiteral("练"),
            QStringLiteral("复习"), QStringLiteral("预习"), QStringLiteral("备考"), QStringLiteral("准备"),
            QStringLiteral("读"), QStringLiteral("写"), QStringLiteral("看"), QStringLiteral("背"),
            QStringLiteral("刷"), QStringLiteral("做"), QStringLiteral("研究"), QStringLiteral("完成"),
            QStringLiteral("专注"), QStringLiteral("冲刺"), QStringLiteral("打卡"), QStringLiteral("我的")
        };
        const QString rawNorm = normalizeForMatch(name);
        QStringList pieces;
        pieces << rawNorm;
        for (const QString &sep : {QStringLiteral(" "), QStringLiteral("·"), QStringLiteral("："), QStringLiteral(":"), QStringLiteral(","), QStringLiteral("，"), QStringLiteral("、")}) {
            if (rawNorm.contains(sep))
                pieces << rawNorm.split(sep, Qt::SkipEmptyParts);
        }
        QString stripped = rawNorm;
        bool changed = true;
        while (changed) {
            changed = false;
            for (const QString &v : verbs) {
                if (stripped.startsWith(v) && stripped.size() > v.size()) {
                    const int restLen = stripped.size() - v.size();
                    const ushort next = stripped.at(v.size()).unicode();
                    if (next >= 0x4E00 && next <= 0x9FFF && restLen >= 1) {
                        stripped = stripped.mid(v.size());
                        changed = true;
                        break;
                    }
                }
            }
        }
        pieces << stripped;
        QStringList out;
        for (const QString &piece : pieces) {
            const QString t = piece.trimmed();
            if (t.size() >= 2 && !out.contains(t) && t != QStringLiteral("学习") && t != QStringLiteral("专注"))
                out << t;
        }
        return out;
    }

    SemanticScore evaluate(const QString &rawText, const TaskProfile &profile) const
    {
        SemanticScore s;
        const QString text = normalizeForMatch(rawText);
        if (text.isEmpty())
            return s;

        QSet<QString> allowedNegTerms;
        if (!profile.isGeneral) {
            for (const ConceptDef &c : concepts) {
                if (!profile.concepts.contains(c.id))
                    continue;
                for (const Term &t : c.terms)
                    allowedNegTerms.insert(t.text);
            }
        }

        int bestSubjectScore = 0;
        QString bestSubjectLabel;
        for (const ConceptDef &c : concepts) {
            if (!c.subject)
                continue;
            const int sc = scoreTerms(text, c.terms);
            if (profile.isGeneral) {
                if (sc > 0) {
                    s.pos += sc;
                    if (sc > bestSubjectScore) {
                        bestSubjectScore = sc;
                        bestSubjectLabel = c.label;
                    }
                }
            } else if (profile.concepts.contains(c.id)) {
                s.pos += sc;
                if (sc > bestSubjectScore) {
                    bestSubjectScore = sc;
                    bestSubjectLabel = c.label;
                }
            } else if (sc > s.other) {
                s.other = sc;
                s.otherLabel = c.label;
                s.otherId = c.id;
            }
        }

        const int generalIdx = conceptIndex.value(QStringLiteral("general"), -1);
        const int examIdx = conceptIndex.value(QStringLiteral("exam"), -1);
        if (profile.isGeneral) {
            const int gScore = generalIdx >= 0 ? scoreTerms(text, concepts[generalIdx].terms) : 0;
            const int eScore = examIdx >= 0 ? scoreTerms(text, concepts[examIdx].terms) : 0;
            s.pos += gScore + eScore;
            if (bestSubjectLabel.isEmpty() || gScore > bestSubjectScore) {
                if (gScore > 0)
                    s.topPosLabel = QStringLiteral("学习");
                else
                    s.topPosLabel = bestSubjectLabel;
            } else {
                s.topPosLabel = bestSubjectLabel;
            }
        } else {
            for (const QString &id : profile.concepts) {
                if (id == QStringLiteral("general") && generalIdx >= 0)
                    s.pos += scoreTerms(text, concepts[generalIdx].terms);
                else if (id == QStringLiteral("exam") && examIdx >= 0) {
                    const int sc = scoreTerms(text, concepts[examIdx].terms);
                    s.pos += sc;
                    if (sc > bestSubjectScore) {
                        bestSubjectScore = sc;
                        bestSubjectLabel = concepts[examIdx].label;
                    }
                }
            }
            s.topPosLabel = bestSubjectLabel;
        }

        for (const QString &token : profile.customTokens) {
            if (token.size() >= 2 && containsTerm(text, token)) {
                s.tokenHit = true;
                s.pos += 6;
                if (s.topPosLabel.isEmpty())
                    s.topPosLabel = token;
                break;
            }
        }
        if (s.topPosLabel.isEmpty() && !profile.customTokens.isEmpty())
            s.topPosLabel = profile.customTokens.first();

        int bestNegWeight = 0;
        for (const Term &t : negativeTerms) {
            if (!profile.isGeneral && allowedNegTerms.contains(t.text))
                continue;
            if (containsTerm(text, t.text)) {
                s.neg += t.weight;
                if (t.weight > bestNegWeight) {
                    bestNegWeight = t.weight;
                    s.topNeg = t.text;
                }
            }
        }
        return s;
    }

    SiteInfo siteInfoFor(const QString &host) const
    {
        SiteInfo info;
        const QString h = host.toLower();
        if (h.isEmpty())
            return info;

        if (isDomainListed(h, kBilibiliDomains, int(sizeof(kBilibiliDomains) / sizeof(kBilibiliDomains[0])))) {
            info.role = SiteRole::Bilibili;
            info.name = QStringLiteral("哔哩哔哩");
            return info;
        }
        if (isDomainListed(h, kYoutubeDomains, int(sizeof(kYoutubeDomains) / sizeof(kYoutubeDomains[0])))) {
            info.role = SiteRole::YouTube;
            info.name = QStringLiteral("YouTube");
            return info;
        }
        if (h == QStringLiteral("scholar.google.com") || h.endsWith(QStringLiteral(".scholar.google.com"))) {
            info.role = SiteRole::Search;
            info.name = QStringLiteral("Google 学术");
            return info;
        }
        if (isDomainListed(h, kHardVideoDomains, int(sizeof(kHardVideoDomains) / sizeof(kHardVideoDomains[0])))) {
            info.role = SiteRole::VideoHard;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        if (isDomainListed(h, kSocialDomains, int(sizeof(kSocialDomains) / sizeof(kSocialDomains[0])))) {
            info.role = SiteRole::Social;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        if (isDomainListed(h, kGameSiteDomains, int(sizeof(kGameSiteDomains) / sizeof(kGameSiteDomains[0])))) {
            info.role = SiteRole::GameSite;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        if (isDomainListed(h, kShoppingDomains, int(sizeof(kShoppingDomains) / sizeof(kShoppingDomains[0])))) {
            info.role = SiteRole::Shopping;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        if (isDomainListed(h, kReferenceDomains, int(sizeof(kReferenceDomains) / sizeof(kReferenceDomains[0])))) {
            info.role = SiteRole::Reference;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        if (isDomainListed(h, kSearchDomains, int(sizeof(kSearchDomains) / sizeof(kSearchDomains[0])))) {
            info.role = SiteRole::Search;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        if (isDomainListed(h, kStudyPlatformDomains, int(sizeof(kStudyPlatformDomains) / sizeof(kStudyPlatformDomains[0])))) {
            info.role = SiteRole::StudyPlatform;
            info.name = NetUtil::siteDisplayName(h);
            return info;
        }
        for (const SubjectPlatformRule &r : kSubjectPlatforms) {
            if (NetUtil::hostMatches(h, QString::fromLatin1(r.domain))) {
                info.role = SiteRole::SubjectPlatform;
                info.name = QString::fromUtf8(r.name);
                for (const QString &d : QString::fromLatin1(r.dominants).split(QLatin1Char('|'), Qt::SkipEmptyParts))
                    info.dominants << d;
                info.mismatchLabel = QString::fromUtf8(r.label);
                return info;
            }
        }
        info.role = SiteRole::Generic;
        info.name = NetUtil::siteDisplayName(h);
        return info;
    }

    QStringList capabilitiesIntersect(const TaskProfile &profile, const AppRule &rule) const
    {
        QStringList hit;
        if (profile.isGeneral)
            return rule.capabilities;
        for (const QString &cap : rule.capabilities) {
            if (profile.concepts.contains(cap))
                hit << cap;
        }
        return hit;
    }

    GuardDecisionResult classifyApp(const ForegroundInfo &fg, const TaskProfile &p) const
    {
        const QString proc = fg.processName.toLower();
        if (systemProcs.contains(proc))
            return neutral(QStringLiteral("app_system"), QStringLiteral("系统界面或番茄专注自身，不计数"));

        AppRule rule;
        if (apps.contains(proc)) {
            rule = apps.value(proc);
        } else if (fg.gameChild) {
            rule = AppRule{QStringLiteral("game"), QStringLiteral("游戏"), {}, true};
        } else {
            // 未收录应用：先看进程名/标题是否有明显的游戏、影视、模拟器等信号。
            // 有信号不直接判分心，而是弹出一次确认，避免误杀新出现的学习工具；
            // 完全无信号的未知工具保持中性、不打扰。
            const SemanticScore sem = evaluate(fg.windowTitle, p);
            const QString titleHint = suspicionHintForText(fg.windowTitle);
            const QString nameHint = suspicionHintForHost(proc);
            const bool suspiciousName = !nameHint.isEmpty() || proc.contains(QStringLiteral("game"))
                || proc.contains(QStringLiteral("emu")) || proc.contains(QStringLiteral("yuzu"))
                || proc.contains(QStringLiteral("ryujinx")) || proc.contains(QStringLiteral("ppsspp"))
                || proc.contains(QStringLiteral("retroarch")) || proc.contains(QStringLiteral("pcsx2"))
                || proc.contains(QStringLiteral("rpcs3")) || proc.contains(QStringLiteral("dolphin"));
            if (sem.neg >= 2 || !titleHint.isEmpty() || suspiciousName)
                return ambiguous(QStringLiteral("app_ambiguous"),
                                 QStringLiteral("疑似游戏/娱乐类应用，未在内置名单中，需要你确认是否与「%1」有关")
                                     .arg(Model::shortTaskName(p.name)));
            return neutral(QStringLiteral("app_unknown"), QStringLiteral("未收录应用，保守不计数"));
        }

        if (rule.kind == QStringLiteral("game")) {
            // 游戏只认进程指纹（含游戏平台子进程），窗口标题里出现“学习/数学”也不会翻案。
            return distract(QStringLiteral("app_game"), QStringLiteral("检测到游戏/游戏平台进程（按应用指纹识别）"));
        }
        if (rule.kind == QStringLiteral("social")) {
            return distract(QStringLiteral("app_social"), QStringLiteral("社交/聊天应用，与当前用途无关"));
        }

        const QString title = fg.windowTitle;
        const SemanticScore sem = evaluate(title, p);

        if (rule.kind == QStringLiteral("video")) {
            if (strongRelevant(sem))
                return relevant(QStringLiteral("app_video_relevant"), QStringLiteral("影音标题与「%1」相关，计入专注").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("app_video"), QStringLiteral("影音应用正在播放与「%1」无关的内容").arg(Model::shortTaskName(p.name)));
        }

        if (rule.kind == QStringLiteral("productivity")) {
            const QStringList capsHit = capabilitiesIntersect(p, rule);
            if (!capsHit.isEmpty()) {
                return relevant(QStringLiteral("app_tool_relevant"),
                                QStringLiteral("%1与当前用途匹配").arg(rule.label));
            }
            if (strongRelevant(sem)) {
                return relevant(QStringLiteral("app_tool_semantic"),
                                QStringLiteral("窗口标题与「%1」相关").arg(Model::shortTaskName(p.name)));
            }
            if (sem.other >= 3) {
                return distract(QStringLiteral("app_tool_other"),
                                QStringLiteral("窗口内容属于「%1」，与当前用途不符").arg(sem.otherLabel));
            }
            if (rule.strong) {
                return distract(QStringLiteral("app_tool_mismatch"),
                                QStringLiteral("%1偏向其他方向，与当前用途不符").arg(rule.label));
            }
            return neutral(QStringLiteral("app_tool_neutral"), QStringLiteral("中性工具窗口，未发现与用途冲突的内容"));
        }
        return neutral(QStringLiteral("app_unknown"), QStringLiteral("未收录应用，保守不计数"));
    }

    GuardDecisionResult classifySearchLike(const QString &pageTitle, const QString &query,
                                           const TaskProfile &p, const QString &siteLabel) const
    {
        const QString text = query.isEmpty() ? pageTitle : query;
        const SemanticScore s = evaluate(text, p);
        if (strongRelevant(s)) {
            return relevant(QStringLiteral("search_relevant"),
                            QStringLiteral("%1搜索词与「%2」相关").arg(siteLabel, Model::shortTaskName(p.name)));
        }
        if (s.neg >= 2) {
            return distract(QStringLiteral("search_ent"),
                            QStringLiteral("%1搜索词含「%2」等娱乐信号").arg(siteLabel, s.topNeg));
        }
        if (hasOtherSubject(s)) {
            return otherSubject(QStringLiteral("search_other"),
                                QStringLiteral("%1搜索词指向「%2」，与当前用途不符").arg(siteLabel, s.otherLabel),
                                taskNameForConcept(s.otherId), s.otherLabel);
        }
        return neutral(QStringLiteral("search_neutral"),
                       QStringLiteral("%1搜索页未显示明确的学习或娱乐意图，保守不计数").arg(siteLabel));
    }

    GuardDecisionResult classifyBilibili(const ForegroundInfo &fg, const TaskProfile &p, const SemanticScore &s) const
    {
        const QString host = fg.host.toLower();
        const QString path = fg.path.toLower();
        const bool searchHost = host.startsWith(QStringLiteral("search."));

        if (searchHost || path.startsWith(QStringLiteral("/search")))
            return classifySearchLike(fg.pageTitle, fg.query, p, QStringLiteral("哔哩哔哩"));

        if (path.startsWith(QStringLiteral("/cheese")))
            return relevant(QStringLiteral("bilibili_course"), QStringLiteral("B 站课堂课程页，计入专注"));

        if (path.isEmpty() || path == QStringLiteral("/")) {
            if (strongRelevant(s))
                return relevant(QStringLiteral("bilibili_relevant"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            return neutral(QStringLiteral("bilibili_home"), QStringLiteral("B 站首页，未进入具体内容，保守不计数"));
        }

        if (path.startsWith(QStringLiteral("/bangumi")) || path.startsWith(QStringLiteral("/anime"))
            || path.startsWith(QStringLiteral("/guochuang")) || path.startsWith(QStringLiteral("/cinephile"))
            || path.startsWith(QStringLiteral("/movie")) || path.startsWith(QStringLiteral("/tv"))) {
            if (s.pos >= 5 && strongRelevant(s))
                return relevant(QStringLiteral("bilibili_relevant"), QStringLiteral("标题内容与「%1」高度相关").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("bilibili_bangumi"), QStringLiteral("B 站番剧/影视分区，与当前用途无关"));
        }

        const bool isVideoPlayer = path.startsWith(QStringLiteral("/video/"))
            || path.startsWith(QStringLiteral("/medialist/play/"))
            || path.startsWith(QStringLiteral("/festival/"));
        if (isVideoPlayer) {
            if (strongRelevant(s))
                return relevant(QStringLiteral("bilibili_video_relevant"),
                                QStringLiteral("视频标题与「%1」相关").arg(Model::shortTaskName(p.name)));
            if (s.neg >= 2)
                return distract(QStringLiteral("bilibili_video_ent"),
                                QStringLiteral("视频标题含「%1」等娱乐信号").arg(s.topNeg));
            if (hasOtherSubject(s))
                return otherSubject(QStringLiteral("bilibili_video_other"),
                                    QStringLiteral("视频属于「%1」，与当前用途不符").arg(s.otherLabel),
                                    taskNameForConcept(s.otherId), s.otherLabel);
            return distract(QStringLiteral("bilibili_video"),
                            QStringLiteral("正在播放与「%1」无关的视频").arg(Model::shortTaskName(p.name)));
        }

        if (path.startsWith(QStringLiteral("/read/")) || path.startsWith(QStringLiteral("/opus/"))
            || path.startsWith(QStringLiteral("/note/")) || path.startsWith(QStringLiteral("/article/"))) {
            if (strongRelevant(s))
                return relevant(QStringLiteral("bilibili_article_relevant"), QStringLiteral("图文内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            if (s.neg >= 2)
                return distract(QStringLiteral("bilibili_article_off"),
                                QStringLiteral("图文标题含「%1」等娱乐信号").arg(s.topNeg));
            if (hasOtherSubject(s))
                return otherSubject(QStringLiteral("bilibili_article_other"),
                                    QStringLiteral("图文属于「%1」，与当前用途不符").arg(s.otherLabel),
                                    taskNameForConcept(s.otherId), s.otherLabel);
            return neutral(QStringLiteral("bilibili_article"), QStringLiteral("B 站图文页面，未确认与用途相关，保守不计数"));
        }

        if (path.startsWith(QStringLiteral("/v/"))) {
            if (path.contains(QStringLiteral("knowledge")) || path.contains(QStringLiteral("tech"))) {
                if (p.isGeneral || strongRelevant(s))
                    return relevant(QStringLiteral("bilibili_knowledge"), QStringLiteral("B 站知识/科技分区，计入专注"));
                return neutral(QStringLiteral("bilibili_knowledge"), QStringLiteral("知识/科技分区，未确认与当前用途直接相关"));
            }
            if (strongRelevant(s))
                return relevant(QStringLiteral("bilibili_relevant"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("bilibili_feed"), QStringLiteral("B 站热门/娱乐分区，与当前用途无关"));
        }

        if (strongRelevant(s))
            return relevant(QStringLiteral("bilibili_page_relevant"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
        if (s.neg >= 2)
            return distract(QStringLiteral("bilibili_page_off"), QStringLiteral("页面标题含「%1」等娱乐信号").arg(s.topNeg));
        return neutral(QStringLiteral("bilibili_page"), QStringLiteral("B 站页面，未确认与用途相关，保守不计数"));
    }

    GuardDecisionResult classifyYouTube(const ForegroundInfo &fg, const TaskProfile &p, const SemanticScore &s) const
    {
        const QString host = fg.host.toLower();
        const QString path = fg.path.toLower();
        if (path.startsWith(QStringLiteral("/results")))
            return classifySearchLike(fg.pageTitle, fg.query, p, QStringLiteral("YouTube"));

        const bool player = path.startsWith(QStringLiteral("/watch")) || path.startsWith(QStringLiteral("/shorts"))
            || path.startsWith(QStringLiteral("/live")) || host == QStringLiteral("youtu.be");
        if (player) {
            if (strongRelevant(s))
                return relevant(QStringLiteral("youtube_relevant"), QStringLiteral("视频标题与「%1」相关").arg(Model::shortTaskName(p.name)));
            if (s.neg >= 2)
                return distract(QStringLiteral("youtube_video_ent"), QStringLiteral("视频标题含「%1」等娱乐信号").arg(s.topNeg));
            if (hasOtherSubject(s))
                return otherSubject(QStringLiteral("youtube_video_other"),
                                    QStringLiteral("视频属于「%1」，与当前用途不符").arg(s.otherLabel),
                                    taskNameForConcept(s.otherId), s.otherLabel);
            return distract(QStringLiteral("youtube_video"), QStringLiteral("YouTube 视频与「%1」无关").arg(Model::shortTaskName(p.name)));
        }

        if (strongRelevant(s))
            return relevant(QStringLiteral("youtube_relevant"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
        if (s.neg >= 2)
            return distract(QStringLiteral("youtube_ent"), QStringLiteral("YouTube 页面含「%1」等娱乐信号").arg(s.topNeg));
        if (hasOtherSubject(s))
            return otherSubject(QStringLiteral("youtube_other"),
                                QStringLiteral("YouTube 页面属于「%1」，与当前用途不符").arg(s.otherLabel),
                                taskNameForConcept(s.otherId), s.otherLabel);
        return neutral(QStringLiteral("youtube_page"), QStringLiteral("YouTube 页面未显示明确倾向，保守不计数"));
    }

    GuardDecisionResult classifyGeneric(const ForegroundInfo &fg, const TaskProfile &p) const
    {
        const QString extra = NetUtil::urlDecodedPath(fg.path);
        const SemanticScore s = evaluate(fg.pageTitle + QLatin1Char(' ') + fg.query + QLatin1Char(' ') + extra, p);
        if (strongRelevant(s))
            return relevant(QStringLiteral("web_relevant"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
        if (hasOtherSubject(s))
            return otherSubject(QStringLiteral("web_other"),
                                QStringLiteral("页面内容属于「%1」，与当前用途不符").arg(s.otherLabel),
                                taskNameForConcept(s.otherId), s.otherLabel);
        if (s.neg >= 2)
            return distract(QStringLiteral("web_ent"), QStringLiteral("页面标题含「%1」等娱乐信号").arg(s.topNeg));
        // 只对带明显游戏/资源/下载弱信号、又不在内置名单里的页面询问一次，普通中性网站不打扰。
        const QString hint = suspicionHintForHost(fg.host).isEmpty()
            ? suspicionHintForText(fg.pageTitle + QLatin1Char(' ') + extra + QLatin1Char(' ') + fg.query)
            : suspicionHintForHost(fg.host);
        if (!hint.isEmpty())
            return ambiguous(QStringLiteral("web_ambiguous"),
                             QStringLiteral("疑似%1，未在内置名单中，需要你确认是否与「%2」有关")
                                 .arg(hint, Model::shortTaskName(p.name)));
        return neutral(QStringLiteral("web_neutral"), QStringLiteral("未识别为学习或娱乐内容，保守不计数"));
    }

    GuardDecisionResult classifyBrowser(const ForegroundInfo &fgIn, const TaskProfile &p) const
    {
        ForegroundInfo fg = fgIn;
        if (fg.pageTitle.isEmpty())
            fg.pageTitle = NetUtil::stripBrowserSuffix(fg.windowTitle, fg.processName);
        if (fg.host.isEmpty() && !fg.url.isEmpty())
            NetUtil::parseUrl(fg.url, &fg.host, &fg.path, &fg.query);
        if (fg.host.isEmpty())
            fg.host = NetUtil::inferHostFromTitle(fg.pageTitle);
        fg.host = fg.host.toLower();
        while (fg.host.startsWith(QStringLiteral("www.")))
            fg.host = fg.host.mid(4);

        if (fg.url.startsWith(QStringLiteral("edge://"), Qt::CaseInsensitive)
            || fg.url.startsWith(QStringLiteral("chrome://"), Qt::CaseInsensitive)
            || fg.url.startsWith(QStringLiteral("about:"), Qt::CaseInsensitive)
            || fg.url.startsWith(QStringLiteral("brave://"), Qt::CaseInsensitive)
            || fg.url.startsWith(QStringLiteral("opera://"), Qt::CaseInsensitive)
            || fg.url.startsWith(QStringLiteral("vivaldi://"), Qt::CaseInsensitive)
            || fg.url.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)
            || (!fg.url.isEmpty() && !fg.url.startsWith(QStringLiteral("http"), Qt::CaseInsensitive) && fg.host.isEmpty())) {
            return neutral(QStringLiteral("browser_internal"), QStringLiteral("浏览器内部页面，不计数"));
        }

        if (fg.host.isEmpty()) {
            const SemanticScore s = evaluate(fg.pageTitle, p);
            if (strongRelevant(s))
                return relevant(QStringLiteral("browser_title_relevant"), QStringLiteral("标签页标题与「%1」相关").arg(Model::shortTaskName(p.name)));
            if (s.neg >= 2)
                return distract(QStringLiteral("browser_title_ent"), QStringLiteral("标签页标题含「%1」等娱乐信号").arg(s.topNeg));
            if (hasOtherSubject(s))
                return otherSubject(QStringLiteral("browser_title_other"),
                                    QStringLiteral("标签页内容属于「%1」，与当前用途不符").arg(s.otherLabel),
                                    taskNameForConcept(s.otherId), s.otherLabel);
            const QString hint = suspicionHintForText(fg.pageTitle);
            if (!hint.isEmpty())
                return ambiguous(QStringLiteral("web_ambiguous"),
                                 QStringLiteral("疑似%1，未在内置名单中，需要你确认是否与「%2」有关")
                                     .arg(hint, Model::shortTaskName(p.name)));
            return neutral(QStringLiteral("browser_unknown"), QStringLiteral("未取得网址且标题无明显倾向，保守不计数"));
        }

        const SiteInfo info = siteInfoFor(fg.host);
        const SemanticScore sem = evaluate(fg.pageTitle + QLatin1Char(' ') + fg.query, p);

        switch (info.role) {
        case SiteRole::Internal:
            return neutral(QStringLiteral("browser_internal"), QStringLiteral("浏览器内部页面，不计数"));
        case SiteRole::Bilibili:
            return classifyBilibili(fg, p, sem);
        case SiteRole::YouTube:
            return classifyYouTube(fg, p, sem);
        case SiteRole::VideoHard:
            if (strongRelevant(sem))
                return relevant(QStringLiteral("video_relevant"), QStringLiteral("标题内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("video_site"),
                            QStringLiteral("%1 属于视频/影音平台，与「%2」无关").arg(info.name, Model::shortTaskName(p.name)));
        case SiteRole::Social:
            if (strongRelevant(sem))
                return relevant(QStringLiteral("social_relevant"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("social_site"), QStringLiteral("%1 属于社交/短视频站点，与当前用途无关").arg(info.name));
        case SiteRole::GameSite:
            if (!p.hasBuiltInConcept && strongRelevant(sem))
                return relevant(QStringLiteral("game_site_custom"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("game_site"), QStringLiteral("%1 属于游戏站点，与当前用途无关").arg(info.name));
        case SiteRole::Shopping:
            if (!p.hasBuiltInConcept && strongRelevant(sem))
                return relevant(QStringLiteral("shopping_custom"), QStringLiteral("页面内容与「%1」相关").arg(Model::shortTaskName(p.name)));
            return distract(QStringLiteral("shopping_site"), QStringLiteral("%1 属于购物站点，与当前用途无关").arg(info.name));
        case SiteRole::Search:
            return classifySearchLike(fg.pageTitle, fg.query, p, info.name);
        case SiteRole::StudyPlatform:
            if (strongRelevant(sem))
                return relevant(QStringLiteral("study_platform_relevant"), QStringLiteral("%1 页面与「%2」相关").arg(info.name, Model::shortTaskName(p.name)));
            if (p.isGeneral)
                return relevant(QStringLiteral("study_platform_general"), QStringLiteral("%1 属于学习平台，计入专注").arg(info.name));
            if (sem.neg >= 2)
                return distract(QStringLiteral("study_platform_ent"), QStringLiteral("%1 页面含「%2」等娱乐信号").arg(info.name, sem.topNeg));
            if (hasOtherSubject(sem))
                return otherSubject(QStringLiteral("study_platform_other"),
                                    QStringLiteral("%1 页面属于「%2」，与当前用途不符").arg(info.name, sem.otherLabel),
                                    taskNameForConcept(sem.otherId), sem.otherLabel);
            return neutral(QStringLiteral("study_platform_neutral"), QStringLiteral("%1 页面未显示与用途直接相关的内容，保守不计数").arg(info.name));
        case SiteRole::SubjectPlatform: {
            if (strongRelevant(sem))
                return relevant(QStringLiteral("subject_platform_relevant"), QStringLiteral("%1 页面与「%2」相关").arg(info.name, Model::shortTaskName(p.name)));
            if (p.isGeneral)
                return relevant(QStringLiteral("subject_platform_general"), QStringLiteral("%1 属于学习平台，计入专注").arg(info.name));
            if (p.hasAnyConcept(info.dominants))
                return relevant(QStringLiteral("subject_platform_match"), QStringLiteral("%1 对应「%2」方向，计入专注").arg(info.name, info.mismatchLabel));
            if (sem.neg >= 2)
                return distract(QStringLiteral("subject_platform_ent"), QStringLiteral("%1 页面含「%2」等娱乐信号").arg(info.name, sem.topNeg));
            if (hasOtherSubject(sem)) {
                return otherSubject(QStringLiteral("subject_platform_other"),
                                    QStringLiteral("%1 页面属于「%2」，与当前用途不符").arg(info.name, sem.otherLabel),
                                    taskNameForConcept(sem.otherId), sem.otherLabel);
            }
            // 站点本身就是另一个学科方向（如学英语时打开 Desmos / GitHub），优先建议切换而不是直接判分心。
            for (const QString &d : info.dominants) {
                const QString suggested = taskNameForConcept(d);
                if (!suggested.isEmpty() && !p.hasAnyConcept({d})) {
                    return otherSubject(QStringLiteral("subject_platform_mismatch"),
                                        QStringLiteral("%1 以%2为主，与「%3」不符").arg(info.name, info.mismatchLabel, Model::shortTaskName(p.name)),
                                        suggested, info.mismatchLabel);
                }
            }
            return distract(QStringLiteral("subject_platform_mismatch"),
                            QStringLiteral("%1 以%2为主，与「%3」不符").arg(info.name, info.mismatchLabel, Model::shortTaskName(p.name)));
        }
        case SiteRole::Reference:
            if (strongRelevant(sem))
                return relevant(QStringLiteral("reference_relevant"), QStringLiteral("%1 页面与「%2」相关").arg(info.name, Model::shortTaskName(p.name)));
            if (sem.neg >= 2)
                return distract(QStringLiteral("reference_ent"), QStringLiteral("%1 页面含「%2」等娱乐信号").arg(info.name, sem.topNeg));
            if (hasOtherSubject(sem))
                return otherSubject(QStringLiteral("reference_other"),
                                    QStringLiteral("%1 页面属于「%2」，与当前用途不符").arg(info.name, sem.otherLabel),
                                    taskNameForConcept(sem.otherId), sem.otherLabel);
            return neutral(QStringLiteral("reference_neutral"), QStringLiteral("%1 页面未确认与用途相关，保守不计数").arg(info.name));
        case SiteRole::Generic:
        default:
            return classifyGeneric(fg, p);
        }
    }

    GuardDecisionResult classify(const ForegroundInfo &fgIn, const TaskProfile &profile) const
    {
        ForegroundInfo fg = fgIn;
        if (fg.processName.isEmpty())
            return neutral(QStringLiteral("none"), QStringLiteral("未检测到前台窗口"));

        const QString proc = fg.processName.toLower();
        fg.host = fg.host.toLower();
        while (fg.host.startsWith(QStringLiteral("www.")))
            fg.host = fg.host.mid(4);

        if (browsers.contains(proc))
            fg.isBrowser = true;

        if (fg.isBrowser && fg.host.isEmpty() && !fg.url.isEmpty())
            NetUtil::parseUrl(fg.url, &fg.host, &fg.path, &fg.query);
        if (fg.isBrowser && fg.host.isEmpty()) {
            const QString pt = fg.pageTitle.isEmpty() ? NetUtil::stripBrowserSuffix(fg.windowTitle, proc) : fg.pageTitle;
            fg.host = NetUtil::inferHostFromTitle(pt).toLower();
        }
        fg.host = fg.host.toLower();

        if (matchesAnyRule(trustedRules, proc, fg.host))
            return relevant(QStringLiteral("rule_trusted"), QStringLiteral("命中你的信任名单，始终算作相关"));
        if (matchesAnyRule(blockedRules, proc, fg.host))
            return distract(QStringLiteral("rule_blocked"), QStringLiteral("命中你的屏蔽名单，始终算作分心"));
        if (matchesSessionTrust(fg))
            return relevant(QStringLiteral("session_trusted"), QStringLiteral("你已把当前页面标记为学习内容"));
        if (matchesSessionReject(fg))
            return distract(QStringLiteral("session_rejected"), QStringLiteral("你已确认当前内容与用途无关"));

        if (fg.isBrowser)
            return classifyBrowser(fg, profile);
        return classifyApp(fg, profile);
    }
};

/* ========================================================================== */
/* OfflineClassifier                                                          */
/* ========================================================================== */

OfflineClassifier::OfflineClassifier()
    : d(new Impl)
{
}

OfflineClassifier::~OfflineClassifier() = default;

void OfflineClassifier::setCustomRules(const QStringList &trustedRules, const QStringList &blockedRules)
{
    d->trustedRules = trustedRules;
    d->blockedRules = blockedRules;
}

void OfflineClassifier::setSessionTrust(const QStringList &pageSignatures, const QStringList &trustedProcesses)
{
    d->sessionSignatures = pageSignatures;
    d->sessionProcs = trustedProcesses;
}

void OfflineClassifier::clearSessionTrust()
{
    d->sessionSignatures.clear();
    d->sessionProcs.clear();
}

void OfflineClassifier::setSessionReject(const QStringList &pageSignatures, const QStringList &rejectedProcesses)
{
    d->sessionRejectedSignatures = pageSignatures;
    d->sessionRejectedProcs = rejectedProcesses;
}

void OfflineClassifier::clearSessionReject()
{
    d->sessionRejectedSignatures.clear();
    d->sessionRejectedProcs.clear();
}

TaskProfile OfflineClassifier::buildTaskProfile(const QString &taskName) const
{
    return d->buildProfile(taskName);
}

GuardDecisionResult OfflineClassifier::classify(const ForegroundInfo &fg, const TaskProfile &profile) const
{
    return d->classify(fg, profile);
}

bool OfflineClassifier::isBrowserProcess(const QString &processName)
{
    const QString p = processName.toLower();
    static const QSet<QString> names = {
        QStringLiteral("chrome.exe"), QStringLiteral("msedge.exe"), QStringLiteral("firefox.exe"),
        QStringLiteral("brave.exe"), QStringLiteral("opera.exe"), QStringLiteral("vivaldi.exe"),
        QStringLiteral("chromium.exe"), QStringLiteral("arc.exe"), QStringLiteral("waterfox.exe"),
        QStringLiteral("librewolf.exe"), QStringLiteral("floorp.exe"), QStringLiteral("360se.exe"),
        QStringLiteral("360chrome.exe"), QStringLiteral("360chromex.exe"), QStringLiteral("qqbrowser.exe"),
        QStringLiteral("sogouexplorer.exe"), QStringLiteral("2345explorer.exe"), QStringLiteral("liebao.exe"),
        QStringLiteral("quarkpc.exe"), QStringLiteral("quark.exe"), QStringLiteral("ucbrowser.exe"),
        QStringLiteral("maxthon.exe"), QStringLiteral("theworld.exe"), QStringLiteral("avastbrowser.exe"),
        QStringLiteral("torch.exe")
    };
    return names.contains(p);
}

bool OfflineClassifier::isGameLauncher(const QString &processName)
{
    static const QSet<QString> names = {
        QStringLiteral("steam.exe"), QStringLiteral("epicgameslauncher.exe"), QStringLiteral("wegame.exe"),
        QStringLiteral("battle.net.exe"), QStringLiteral("battlenet.exe"), QStringLiteral("origin.exe"),
        QStringLiteral("eaapp.exe"), QStringLiteral("ubisoftconnect.exe"), QStringLiteral("upc.exe"),
        QStringLiteral("riotclientservices.exe")
    };
    return names.contains(processName.toLower());
}

bool OfflineClassifier::isProtectedProcess(const QString &processName)
{
    const QString p = processName.toLower();
    static const QSet<QString> names = {
        QStringLiteral("explorer.exe"), QStringLiteral("dwm.exe"), QStringLiteral("csrss.exe"),
        QStringLiteral("winlogon.exe"), QStringLiteral("wininit.exe"), QStringLiteral("services.exe"),
        QStringLiteral("lsass.exe"), QStringLiteral("smss.exe"), QStringLiteral("svchost.exe"),
        QStringLiteral("system"), QStringLiteral("registry"), QStringLiteral("fontdrvhost.exe"),
        QStringLiteral("ctfmon.exe"), QStringLiteral("sihost.exe"), QStringLiteral("taskhostw.exe"),
        QStringLiteral("startmenuexperiencehost.exe"), QStringLiteral("shellexperiencehost.exe"),
        QStringLiteral("searchhost.exe"), QStringLiteral("applicationframehost.exe"),
        QStringLiteral("textinputhost.exe"), QStringLiteral("tomatoalarm.exe")
    };
    return names.contains(p);
}