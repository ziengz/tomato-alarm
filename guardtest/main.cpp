#include "classifier.h"
#include "guard_service.h"
#include "models.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTextStream>
#include <QTimer>

#include <cstdio>

#include <windows.h>
#include <objbase.h>
#include <uiautomation.h>

static int runUiaDebug()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IUIAutomation *uia = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia));
    std::printf("CoCreate hr=0x%08lx uia=%p\n", (unsigned long)hr, (void *)uia);
    if (!uia) return 1;
    HWND hwnd = GetForegroundWindow();
    wchar_t title[512] = {0};
    GetWindowTextW(hwnd, title, 512);
    std::printf("hwnd=%p title=%ls\n", (void *)hwnd, title);
    RECT wr{}; GetWindowRect(hwnd, &wr);
    std::printf("GetWindowRect %ld,%ld %ldx%ld\n", wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);

    IUIAutomationElement *root = nullptr;
    hr = uia->ElementFromHandle(hwnd, &root);
    std::printf("ElementFromHandle hr=0x%08lx root=%p\n", (unsigned long)hr, (void *)root);
    if (!root) return 1;

    RECT ur{}; hr = root->get_CurrentBoundingRectangle(&ur);
    std::printf("root UIA rect hr=0x%08lx %ld,%ld %ldx%ld\n", (unsigned long)hr, ur.left, ur.top, ur.right - ur.left, ur.bottom - ur.top);

    IUIAutomationCacheRequest *cache = nullptr;
    hr = uia->CreateCacheRequest(&cache);
    std::printf("CreateCacheRequest hr=0x%08lx\n", (unsigned long)hr);
    cache->AddProperty(UIA_BoundingRectanglePropertyId);
    cache->AddProperty(UIA_ValueValuePropertyId);
    cache->AddProperty(UIA_NamePropertyId);
    cache->put_TreeScope(TreeScope_Descendants);
    cache->put_AutomationElementMode(AutomationElementMode_None);

    VARIANT var; VariantInit(&var); var.vt = VT_I4; var.lVal = UIA_EditControlTypeId;
    IUIAutomationCondition *cond = nullptr;
    hr = uia->CreatePropertyCondition(UIA_ControlTypePropertyId, var, &cond);
    std::printf("CreatePropertyCondition hr=0x%08lx cond=%p\n", (unsigned long)hr, (void *)cond);
    IUIAutomationElementArray *arr = nullptr;
    hr = root->FindAllBuildCache(TreeScope_Descendants, cond, cache, &arr);
    std::printf("FindAllBuildCache hr=0x%08lx arr=%p\n", (unsigned long)hr, (void *)arr);
    if (arr) {
        int len = 0; arr->get_Length(&len);
        std::printf("cached edits=%d\n", len);
        for (int i = 0; i < qMin(len, 8); ++i) {
            IUIAutomationElement *el = nullptr;
            if (FAILED(arr->GetElement(i, &el)) || !el) continue;
            RECT r{}; HRESULT hr2 = el->get_CachedBoundingRectangle(&r);
            VARIANT v; VariantInit(&v);
            HRESULT hr3 = el->GetCachedPropertyValue(UIA_ValueValuePropertyId, &v);
            QString val;
            if (hr3 == S_OK && v.vt == VT_BSTR && v.bstrVal) val = QString::fromWCharArray(v.bstrVal, int(SysStringLen(v.bstrVal)));
            std::printf("  [%d] rectHr=0x%08lx top=%ld left=%ld w=%ld h=%ld valHr=0x%08lx vt=%d val=[%s]\n",
                        i, (unsigned long)hr2, r.top - wr.top, r.left - wr.left, r.right - r.left, r.bottom - r.top,
                        (unsigned long)hr3, (int)v.vt, val.toUtf8().constData());
            VariantClear(&v);
            el->Release();
        }
        arr->Release();
    }
    // 对比：不带缓存的 FindAll + 当前属性
    IUIAutomationElementArray *arr2 = nullptr;
    hr = root->FindAll(TreeScope_Descendants, cond, &arr2);
    std::printf("FindAll(no cache) hr=0x%08lx arr=%p\n", (unsigned long)hr, (void *)arr2);
    if (arr2) {
        int len = 0; arr2->get_Length(&len);
        std::printf("direct edits=%d\n", len);
        for (int i = 0; i < qMin(len, 8); ++i) {
            IUIAutomationElement *el = nullptr;
            if (FAILED(arr2->GetElement(i, &el)) || !el) continue;
            RECT r{}; HRESULT hr2 = el->get_CurrentBoundingRectangle(&r);
            VARIANT v; VariantInit(&v);
            HRESULT hr3 = el->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v);
            QString val;
            if (hr3 == S_OK && v.vt == VT_BSTR && v.bstrVal) val = QString::fromWCharArray(v.bstrVal, int(SysStringLen(v.bstrVal)));
            std::printf("  [%d] rectHr=0x%08lx top=%ld left=%ld w=%ld h=%ld valHr=0x%08lx vt=%d val=[%s]\n",
                        i, (unsigned long)hr2, r.top - wr.top, r.left - wr.left, r.right - r.left, r.bottom - r.top,
                        (unsigned long)hr3, (int)v.vt, val.toUtf8().constData());
            VariantClear(&v);
            el->Release();
        }
        arr2->Release();
    }
    cond->Release(); cache->Release(); root->Release(); uia->Release();
    CoUninitialize();
    return 0;
}

static int g_pass = 0;
static int g_fail = 0;

static QString decisionName(GuardDecision d)
{
    switch (d) {
    case GuardDecision::Relevant: return QStringLiteral("Relevant");
    case GuardDecision::Neutral: return QStringLiteral("Neutral");
    case GuardDecision::Distract: return QStringLiteral("Distract");
    case GuardDecision::Ambiguous: return QStringLiteral("Ambiguous");
    case GuardDecision::OtherSubject: return QStringLiteral("OtherSubject");
    }
    return QStringLiteral("?");
}

static ForegroundInfo appFg(const QString &proc, const QString &title)
{
    ForegroundInfo f;
    f.processName = proc;
    f.windowTitle = title;
    return f;
}

static ForegroundInfo browserFg(const QString &url, const QString &pageTitle, const QString &proc = QStringLiteral("msedge.exe"))
{
    ForegroundInfo f;
    f.processName = proc;
    f.isBrowser = true;
    f.url = url;
    f.windowTitle = pageTitle + QStringLiteral(" - Microsoft Edge");
    NetUtil::parseUrl(url, &f.host, &f.path, &f.query);
    return f;
}

static void check(OfflineClassifier &clf, const QString &label, const QString &task,
                  const ForegroundInfo &fg, GuardDecision expected, const QString &expectCategoryPrefix = QString())
{
    const TaskProfile p = clf.buildTaskProfile(task);
    const GuardDecisionResult r = clf.classify(fg, p);
    bool ok = (r.decision == expected);
    if (ok && !expectCategoryPrefix.isEmpty() && !r.category.startsWith(expectCategoryPrefix))
        ok = false;
    if (ok) ++g_pass; else ++g_fail;
    std::printf("%s  [%s] task=%s -> %s (%s) %s\n", ok ? "PASS" : "FAIL",
                label.toUtf8().constData(), task.toUtf8().constData(),
                decisionName(r.decision).toUtf8().constData(), r.category.toUtf8().constData(),
                r.reason.toUtf8().constData());
}

static void checkCustom(OfflineClassifier &clf, const QString &label, const QString &task,
                        const ForegroundInfo &fg, GuardDecision expected, const QStringList &trusted,
                        const QStringList &blocked, const QString &expectCategoryPrefix = QString())
{
    clf.setCustomRules(trusted, blocked);
    check(clf, label, task, fg, expected, expectCategoryPrefix);
    clf.setCustomRules({}, {});
}

static int runClassifyTests()
{
    OfflineClassifier clf;

    // 1. B 站搜索：学习词 -> 相关；娱乐词 -> 分心；其他学科 -> 分心
    check(clf, QStringLiteral("B站搜索高数"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E9%AB%98%E7%AD%89%E6%95%B0%E5%AD%A6%20%E5%AE%8B%E6%B5%A9"),
                    QStringLiteral("高等数学 宋浩_哔哩哔哩_bilibili")),
          GuardDecision::Relevant, QStringLiteral("search_relevant"));
    check(clf, QStringLiteral("B站搜索线性代数"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E7%BA%BF%E6%80%A7%E4%BB%A3%E6%95%B0"),
                    QStringLiteral("线性代数-哔哩哔哩_bilibili")),
          GuardDecision::Relevant, QStringLiteral("search_relevant"));
    check(clf, QStringLiteral("B站搜索电影解说"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E7%94%B5%E5%BD%B1%E8%A7%A3%E8%AF%B4"),
                    QStringLiteral("电影解说-哔哩哔哩_bilibili")),
          GuardDecision::Distract, QStringLiteral("search_ent"));
    check(clf, QStringLiteral("B站搜索游戏"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E6%B8%B8%E6%88%8F%E5%AE%9E%E5%86%B5"),
                    QStringLiteral("游戏实况-哔哩哔哩_bilibili")),
          GuardDecision::Distract, QStringLiteral("search_ent"));
    check(clf, QStringLiteral("B站搜索其他学科"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=Python%20%E5%85%A5%E9%97%A8%E6%95%99%E7%A8%8B"),
                    QStringLiteral("Python 入门教程-哔哩哔哩_bilibili")),
          GuardDecision::OtherSubject, QStringLiteral("search_other"));
    check(clf, QStringLiteral("B站搜索无倾向"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E7%94%9F%E6%B4%BB"),
                    QStringLiteral("生活-哔哩哔哩_bilibili")),
          GuardDecision::Neutral, QStringLiteral("search_neutral"));

    // 2. B 站播放页：高数教程算相关，电影/游戏分心
    check(clf, QStringLiteral("B站高数视频"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mD"),
                    QStringLiteral("【高等数学】宋浩老师 线性代数 完整教程_哔哩哔哩_bilibili")),
          GuardDecision::Relevant, QStringLiteral("bilibili_video_relevant"));
    check(clf, QStringLiteral("B站电影解说视频"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mE"),
                    QStringLiteral("【电影解说】十分钟看完一部悬疑大片_哔哩哔哩_bilibili")),
          GuardDecision::Distract, QStringLiteral("bilibili_video"));
    check(clf, QStringLiteral("B站游戏视频"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mF"),
                    QStringLiteral("原神 游戏实况 第12期_哔哩哔哩_bilibili")),
          GuardDecision::Distract, QStringLiteral("bilibili_video"));
    check(clf, QStringLiteral("B站番剧"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.bilibili.com/bangumi/play/ep123456"),
                    QStringLiteral("某番剧 第3话_哔哩哔哩_bilibili")),
          GuardDecision::Distract, QStringLiteral("bilibili_bangumi"));
    check(clf, QStringLiteral("B站首页"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.bilibili.com/"), QStringLiteral("哔哩哔哩 (゜-゜)つロ 干杯~-bilibili")),
          GuardDecision::Neutral, QStringLiteral("bilibili_home"));
    check(clf, QStringLiteral("B站高数视频+英语用途"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mD"),
                    QStringLiteral("【高等数学】宋浩老师 线性代数 完整教程_哔哩哔哩_bilibili")),
          GuardDecision::OtherSubject, QStringLiteral("bilibili_video_other"));
    check(clf, QStringLiteral("B站英语教程"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mG"),
                    QStringLiteral("零基础英语 音标 口语 完整教程_哔哩哔哩_bilibili")),
          GuardDecision::Relevant, QStringLiteral("bilibili_video_relevant"));

    // 3. 爱奇艺等硬视频站
    check(clf, QStringLiteral("爱奇艺电影"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.iqiyi.com/v_1abcdef.html"), QStringLiteral("热播电影 独播剧场-爱奇艺")),
          GuardDecision::Distract, QStringLiteral("video_site"));
    check(clf, QStringLiteral("爱奇艺高数课程"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.iqiyi.com/v_math01.html"), QStringLiteral("高等数学 宋浩 教学视频-爱奇艺")),
          GuardDecision::Relevant, QStringLiteral("video_relevant"));
    check(clf, QStringLiteral("腾讯视频综艺"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://v.qq.com/x/cover/abc.html"), QStringLiteral("热播综艺 第5期-腾讯视频")),
          GuardDecision::Distract, QStringLiteral("video_site"));

    // 4. 桌面应用指纹：游戏标题含“学习”也不翻案；影音应用按标题语义
    check(clf, QStringLiteral("原神标题含学习"), QStringLiteral("学数学"),
          appFg(QStringLiteral("GenshinImpact.exe"), QStringLiteral("高等数学 学习 原神")),
          GuardDecision::Distract, QStringLiteral("app_game"));
    check(clf, QStringLiteral("Steam平台"), QStringLiteral("学英语"),
          appFg(QStringLiteral("steam.exe"), QStringLiteral("Steam")),
          GuardDecision::Distract, QStringLiteral("app_game"));
    check(clf, QStringLiteral("爱奇艺客户端电影"), QStringLiteral("学数学"),
          appFg(QStringLiteral("QyClient.exe"), QStringLiteral("正在播放：复仇者联盟 电影")),
          GuardDecision::Distract, QStringLiteral("app_video"));
    check(clf, QStringLiteral("爱奇艺客户端高数课"), QStringLiteral("学数学"),
          appFg(QStringLiteral("QyClient.exe"), QStringLiteral("高等数学 线性代数 教学视频")),
          GuardDecision::Relevant, QStringLiteral("app_video_relevant"));
    check(clf, QStringLiteral("微信聊天"), QStringLiteral("学英语"),
          appFg(QStringLiteral("WeChat.exe"), QStringLiteral("微信")),
          GuardDecision::Distract, QStringLiteral("app_social"));

    // 5. 生产力工具：能力匹配算相关，学科冲突算分心，中性不计数
    check(clf, QStringLiteral("VSCode写代码"), QStringLiteral("写代码"),
          appFg(QStringLiteral("Code.exe"), QStringLiteral("main.cpp - Visual Studio Code")),
          GuardDecision::Relevant, QStringLiteral("app_tool"));
    check(clf, QStringLiteral("VSCode在学数学时"), QStringLiteral("学数学"),
          appFg(QStringLiteral("Code.exe"), QStringLiteral("main.cpp - Visual Studio Code")),
          GuardDecision::Distract, QStringLiteral("app_tool"));
    check(clf, QStringLiteral("Word写论文"), QStringLiteral("读论文"),
          appFg(QStringLiteral("WINWORD.EXE"), QStringLiteral("毕业论文.docx - Word")),
          GuardDecision::Relevant, QStringLiteral("app_tool"));
    check(clf, QStringLiteral("Anki背单词"), QStringLiteral("学英语"),
          appFg(QStringLiteral("anki.exe"), QStringLiteral("Anki")),
          GuardDecision::Relevant, QStringLiteral("app_tool"));
    check(clf, QStringLiteral("记事本中性"), QStringLiteral("学数学"),
          appFg(QStringLiteral("notepad.exe"), QStringLiteral("无标题 - 记事本")),
          GuardDecision::Neutral, QStringLiteral("app_tool_neutral"));
    check(clf, QStringLiteral("未收录应用中性"), QStringLiteral("学数学"),
          appFg(QStringLiteral("SomeRandomTool.exe"), QStringLiteral("设置")),
          GuardDecision::Neutral, QStringLiteral("app_unknown"));
    check(clf, QStringLiteral("自身受保护"), QStringLiteral("学数学"),
          appFg(QStringLiteral("TomatoAlarm.exe"), QStringLiteral("番茄专注")),
          GuardDecision::Neutral, QStringLiteral("app_system"));

    // 6. 学习平台/其他网站
    check(clf, QStringLiteral("中国大学MOOC高数"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.icourse163.org/course/THU-1002927001"), QStringLiteral("高等数学_中国大学MOOC(慕课)")),
          GuardDecision::Relevant);
    check(clf, QStringLiteral("普通网页娱乐新闻"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://news.example.com/article/123"), QStringLiteral("某明星八卦 娱乐 热播综艺")),
          GuardDecision::Distract, QStringLiteral("web_"));
    check(clf, QStringLiteral("普通网页无倾向"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://news.example.com/article/456"), QStringLiteral("今日要闻")),
          GuardDecision::Neutral, QStringLiteral("web_neutral"));
    check(clf, QStringLiteral("浏览器内部页"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("edge://newtab/"), QStringLiteral("新建标签页")),
          GuardDecision::Neutral, QStringLiteral("browser_internal"));

    // 7. 用户信任/屏蔽名单
    checkCustom(clf, QStringLiteral("信任爱奇艺"), QStringLiteral("学数学"),
                browserFg(QStringLiteral("https://www.iqiyi.com/v_1abcdef.html"), QStringLiteral("电影-爱奇艺")),
                GuardDecision::Relevant, {QStringLiteral("iqiyi.com")}, {}, QStringLiteral("rule_trusted"));
    checkCustom(clf, QStringLiteral("屏蔽B站"), QStringLiteral("学数学"),
                browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E9%AB%98%E7%AD%89%E6%95%B0%E5%AD%A6"), QStringLiteral("高等数学_哔哩哔哩_bilibili")),
                GuardDecision::Distract, {}, {QStringLiteral("bilibili.com")}, QStringLiteral("rule_blocked"));
    checkCustom(clf, QStringLiteral("信任某进程"), QStringLiteral("学数学"),
                appFg(QStringLiteral("SomeRandomTool.exe"), QStringLiteral("设置")),
                GuardDecision::Relevant, {QStringLiteral("SomeRandomTool.exe")}, {}, QStringLiteral("rule_trusted"));
    checkCustom(clf, QStringLiteral("屏蔽游戏进程"), QStringLiteral("写代码"),
                appFg(QStringLiteral("Code.exe"), QStringLiteral("main.cpp")),
                GuardDecision::Distract, {}, {QStringLiteral("Code.exe")}, QStringLiteral("rule_blocked"));

    // 8. 自定义用途与内置概念
    check(clf, QStringLiteral("数学建模视频"), QStringLiteral("数学建模"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mH"),
                    QStringLiteral("数学建模 美赛 算法 完整教程_哔哩哔哩_bilibili")),
          GuardDecision::Relevant, QStringLiteral("bilibili_video_relevant"));
    check(clf, QStringLiteral("摄影后期PS"), QStringLiteral("摄影后期"),
          appFg(QStringLiteral("Photoshop.exe"), QStringLiteral("Photoshop")),
          GuardDecision::Relevant, QStringLiteral("app_tool"));
    check(clf, QStringLiteral("自定义整理房间搜索"), QStringLiteral("整理房间"),
          browserFg(QStringLiteral("https://search.bilibili.com/all?keyword=%E6%95%B4%E7%90%86%E6%88%BF%E9%97%B4"),
                    QStringLiteral("整理房间-哔哩哔哩_bilibili")),
          GuardDecision::Relevant, QStringLiteral("search_relevant"));
    check(clf, QStringLiteral("自定义整理房间-vlog"),
          QStringLiteral("整理房间"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mI"),
                    QStringLiteral("整理房间 vlog 日常_哔哩哔哩_bilibili")),
          GuardDecision::Distract, QStringLiteral("bilibili_video_ent"));

    // 9. 会话内一次性信任当前页面
    clf.setSessionTrust({QStringLiteral("iqiyi.com|热播电影 独播剧场-爱奇艺")}, {});
    check(clf, QStringLiteral("会话信任当前页"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.iqiyi.com/v_1abcdef.html"), QStringLiteral("热播电影 独播剧场-爱奇艺")),
          GuardDecision::Relevant, QStringLiteral("session_trusted"));
    clf.clearSessionTrust();

    // 10. 疑似游戏/资源站与未知应用：不直接判分心，先进入待确认
    check(clf, QStringLiteral("gamer520首页"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.gamer520.com/"), QStringLiteral("Switch520-Gamer520")),
          GuardDecision::Ambiguous, QStringLiteral("web_ambiguous"));
    check(clf, QStringLiteral("gamer520后花园"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.gamer520.com/houhuayuan"),
                    QStringLiteral("塞尔达传说 王国之泪 豪华中文 全DLC 解压即撸")),
          GuardDecision::Ambiguous, QStringLiteral("web_ambiguous"));
    check(clf, QStringLiteral("普通下载站不打扰"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.example.com/article/789"), QStringLiteral("软件安装与使用教程")),
          GuardDecision::Neutral, QStringLiteral("web_neutral"));
    check(clf, QStringLiteral("未知应用标题含原神游戏"), QStringLiteral("学数学"),
          appFg(QStringLiteral("SomeNewLauncher.exe"), QStringLiteral("原神 游戏启动器")),
          GuardDecision::Ambiguous, QStringLiteral("app_ambiguous"));
    check(clf, QStringLiteral("未知应用模拟器进程"), QStringLiteral("学数学"),
          appFg(QStringLiteral("yuzu.exe"), QStringLiteral("yuzu Main Window")),
          GuardDecision::Ambiguous, QStringLiteral("app_ambiguous"));
    check(clf, QStringLiteral("未知应用普通设置"), QStringLiteral("学数学"),
          appFg(QStringLiteral("SomeRandomTool.exe"), QStringLiteral("设置")),
          GuardDecision::Neutral, QStringLiteral("app_unknown"));

    // 11. 其他学习方向：不直接分心，进入“建议切换用途”
    check(clf, QStringLiteral("学英语打开Desmos"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://www.desmos.com/calculator"), QStringLiteral("Desmos | 图形计算器")),
          GuardDecision::OtherSubject, QStringLiteral("subject_platform_mismatch"));
    check(clf, QStringLiteral("学英语看高数文章"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://www.example.com/article/math"), QStringLiteral("高等数学 微积分 线性代数 习题解析")),
          GuardDecision::OtherSubject, QStringLiteral("web_other"));
    check(clf, QStringLiteral("学英语看数学百科"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://baike.baidu.com/item/微积分"), QStringLiteral("微积分 高等数学 线性代数_百度百科")),
          GuardDecision::OtherSubject, QStringLiteral("reference_other"));
    check(clf, QStringLiteral("学数学看英语教程"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.example.com/article/english"), QStringLiteral("英语 四级 词汇 听力 语法 完整教程")),
          GuardDecision::OtherSubject, QStringLiteral("web_other"));
    check(clf, QStringLiteral("学英语看高数视频仍建议切换"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mD"),
                    QStringLiteral("【高等数学】宋浩老师 线性代数 完整教程_哔哩哔哩_bilibili")),
          GuardDecision::OtherSubject, QStringLiteral("bilibili_video_other"));
    check(clf, QStringLiteral("学英语看Python视频建议切换"), QStringLiteral("学英语"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mJ"),
                    QStringLiteral("Python 零基础 完整教程_哔哩哔哩_bilibili")),
          GuardDecision::OtherSubject, QStringLiteral("bilibili_video_other"));
    check(clf, QStringLiteral("学数学看娱乐视频仍直接分心"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mE"),
                    QStringLiteral("【电影解说】十分钟看完一部悬疑大片_哔哩哔哩_bilibili")),
          GuardDecision::Distract);

    // 12. 会话内确认“无关”后，同一页面直接按分心处理
    clf.setSessionReject({QStringLiteral("gamer520.com|Switch520-Gamer520")}, {});
    check(clf, QStringLiteral("会话拒绝gamer520"), QStringLiteral("学数学"),
          browserFg(QStringLiteral("https://www.gamer520.com/"), QStringLiteral("Switch520-Gamer520")),
          GuardDecision::Distract, QStringLiteral("session_rejected"));
    clf.setSessionReject({QStringLiteral("|Gamer520 资源分享")}, {});
    check(clf, QStringLiteral("无网址时仍能拒绝同一页面"), QStringLiteral("学数学"),
          browserFg(QString(), QStringLiteral("Gamer520 资源分享")),
          GuardDecision::Distract, QStringLiteral("session_rejected"));
    clf.clearSessionReject();

    std::printf("\nCLASSIFY SUMMARY: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

// 实时守护测试：把当前前台窗口的判定结果打印出来，可按参数执行 enforce。
static int runLive(const QStringList &args)
{
    QCoreApplication &app = *QCoreApplication::instance();
    const QString task = args.size() > 2 ? args.at(2) : QStringLiteral("学数学");
    const int seconds = args.size() > 3 ? args.at(3).toInt() : 5;
    const bool enforce = args.contains(QStringLiteral("--enforce"));

    GuardService guard;
    AppSettings st;
    st.guardEnabled = true;
    st.warnMinutes = 5;

    QEventLoop loop;
    QElapsedTimer timer;
    timer.start();
    int samples = 0;
    GuardTarget target;
    bool hasTarget = false;

    QObject::connect(&guard, &GuardService::sampleReady, &app, [&](const GuardSample &s) {
        ++samples;
        std::printf("SAMPLE #%d proc=%s browser=%d url=[%s] urlFromUia=%d host=%s title=%s page=%s decision=%s category=%s reason=%s\n",
                    samples, s.processName.toUtf8().constData(), s.isBrowser ? 1 : 0,
                    s.url.toUtf8().constData(), s.urlFromUia ? 1 : 0,
                    s.host.toUtf8().constData(), s.windowTitle.toUtf8().constData(),
                    s.pageTitle.toUtf8().constData(), decisionName(s.decision).toUtf8().constData(),
                    s.category.toUtf8().constData(), s.reason.toUtf8().constData());
        std::fflush(stdout);
        if (s.decision == GuardDecision::Distract) {
            target.hwnd = s.hwnd;
            target.pid = s.pid;
            target.processName = s.processName;
            target.windowTitle = s.windowTitle;
            target.pageTitle = s.pageTitle;
            target.host = s.host;
            target.isBrowser = s.isBrowser;
            target.category = s.category;
            target.allowForceKill = s.category == QStringLiteral("app_game")
                || s.category == QStringLiteral("app_video")
                || s.category == QStringLiteral("app_social");
            hasTarget = true;
        }
    });
    QObject::connect(&guard, &GuardService::enforcementFinished, &app, [&](quint64, bool ok, const QString &msg) {
        std::printf("ENFORCEMENT finished ok=%d message=%s\n", ok ? 1 : 0, msg.toUtf8().constData());
        std::fflush(stdout);
        loop.quit();
    });

    guard.startSession(1, task, st);
    QTimer::singleShot(seconds * 1000, &loop, &QEventLoop::quit);
    loop.exec();

    if (enforce && hasTarget) {
        std::printf("ENFORCING proc=%s hwnd=%llu pid=%lld browser=%d category=%s\n",
                    target.processName.toUtf8().constData(),
                    (unsigned long long)target.hwnd, (long long)target.pid,
                    target.isBrowser ? 1 : 0, target.category.toUtf8().constData());
        std::fflush(stdout);
        QEventLoop wait;
        QTimer::singleShot(4000, &wait, &QEventLoop::quit);
        guard.enforceTarget(1, target);
        wait.exec();
    }
    guard.stopSession();
    QCoreApplication::processEvents();
    return 0;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() > 1 && args.at(1) == QStringLiteral("--live"))
        return runLive(args);
    if (args.size() > 1 && args.at(1) == QStringLiteral("--uia"))
        return runUiaDebug();
    return runClassifyTests();
}