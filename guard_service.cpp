#include "guard_service.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QMetaObject>
#include <QRegularExpression>
#include <QThread>
#include <QTimer>
#include <QVariant>
#include <QtMath>

#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <oleauto.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <uiautomation.h>

#include <algorithm>
#include <cwchar>

namespace {

QString processBaseName(const QString &path)
{
    QString p = path;
    const int slash = qMax(p.lastIndexOf(QLatin1Char('\\')), p.lastIndexOf(QLatin1Char('/')));
    if (slash >= 0)
        p = p.mid(slash + 1);
    return p.toLower();
}

QString queryFullProcessName(HANDLE handle)
{
    if (!handle)
        return QString();
    wchar_t buffer[2048];
    DWORD size = DWORD(sizeof(buffer) / sizeof(buffer[0]));
    if (QueryFullProcessImageNameW(handle, 0, buffer, &size) && size > 0)
        return processBaseName(QString::fromWCharArray(buffer, int(size)));
    return QString();
}

bool looksLikeAddressValue(const QString &raw)
{
    const QString v = raw.trimmed();
    if (v.isEmpty() || v.size() > 2048)
        return false;
    if (v.contains(QLatin1Char('\n')) || v.contains(QLatin1Char('\r')))
        return false;
    if (v.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || v.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))
        return true;
    static const QRegularExpression hostStart(
        QStringLiteral("^[a-zA-Z0-9\\-]+(\\.[a-zA-Z0-9\\-]+)+(?::\\d+)?(?:[/?#].*)?$"));
    return hostStart.match(v).hasMatch();
}

bool rectNearTopBar(const RECT &r, const RECT &wr, int w, int h)
{
    const int topOffset = int(r.top - wr.top);
    const int leftOffset = int(r.left - wr.left);
    const int width = int(r.right - r.left);
    const int height = int(r.bottom - r.top);
    if (width <= 0 || height <= 0)
        return false;
    if (topOffset < -12 || topOffset > qMin(220, int(h * 0.24)))
        return false;
    if (leftOffset < -12 || leftOffset > int(w * 0.45))
        return false;
    if (width < qMax(120, int(w * 0.24)))
        return false;
    if (height < 12 || height > 96)
        return false;
    if (r.right > wr.right + 16 || r.bottom > wr.bottom + 4)
        return false;
    return true;
}

void addCacheProperty(IUIAutomationCacheRequest *cache, PROPERTYID id)
{
    if (cache)
        cache->AddProperty(id);
}

QString cachedValueText(IUIAutomationElement *element)
{
    if (!element)
        return QString();
    VARIANT value;
    VariantInit(&value);
    QString result;
    if (SUCCEEDED(element->GetCachedPropertyValue(UIA_ValueValuePropertyId, &value))) {
        if (value.vt == VT_BSTR && value.bstrVal)
            result = QString::fromWCharArray(value.bstrVal, int(SysStringLen(value.bstrVal))).trimmed();
        VariantClear(&value);
    }
    return result;
}

// 通过 UI Automation 读取浏览器地址栏内容。只在浏览器位于前台时调用，且对结果做缓存。
QString queryBrowserUrl(IUIAutomation *uia, HWND hwnd)
{
    if (!uia || !hwnd)
        return QString();

    RECT wr{};
    if (!GetWindowRect(hwnd, &wr))
        return QString();
    const int winW = int(wr.right - wr.left);
    const int winH = int(wr.bottom - wr.top);
    if (winW < 200 || winH < 120)
        return QString();

    IUIAutomationElement *root = nullptr;
    if (FAILED(uia->ElementFromHandle(hwnd, &root)) || !root)
        return QString();

    QString best;
    int bestTop = 100000;
    int bestWidth = 0;

    // 注意：Chromium/Edge 的地址栏元素用 FindAllBuildCache + Mode_None 时，缓存属性会返回
    // E_INVALIDARG（0x80070057）。这里改用 FindAll 后逐个读当前属性；编辑框通常只有 2~4 个，
    // 且结果按窗口句柄+标题缓存 5 秒，开销可以忽略。
    IUIAutomationCondition *cond = nullptr;
    VARIANT var;
    VariantInit(&var);
    var.vt = VT_I4;
    var.lVal = UIA_EditControlTypeId;
    if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, var, &cond)) && cond) {
        IUIAutomationElementArray *arr = nullptr;
        if (SUCCEEDED(root->FindAll(TreeScope_Descendants, cond, &arr)) && arr) {
            int len = 0;
            arr->get_Length(&len);
            const int limit = qMin(len, 120);
            for (int i = 0; i < limit; ++i) {
                IUIAutomationElement *el = nullptr;
                if (FAILED(arr->GetElement(i, &el)) || !el)
                    continue;
                RECT r{};
                if (SUCCEEDED(el->get_CurrentBoundingRectangle(&r))) {
                    VARIANT v;
                    VariantInit(&v);
                    QString text;
                    if (SUCCEEDED(el->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v))) {
                        if (v.vt == VT_BSTR && v.bstrVal)
                            text = QString::fromWCharArray(v.bstrVal, int(SysStringLen(v.bstrVal))).trimmed();
                        VariantClear(&v);
                    }
                    if (!text.isEmpty() && rectNearTopBar(r, wr, winW, winH) && looksLikeAddressValue(text)) {
                        const int top = int(r.top - wr.top);
                        const int width = int(r.right - r.left);
                        if (top < bestTop || (top == bestTop && width > bestWidth)) {
                            bestTop = top;
                            bestWidth = width;
                            best = text;
                        }
                    }
                }
                el->Release();
            }
            arr->Release();
        }
        cond->Release();
    }

    // 回退：部分 Chromium 版本把当前文档 URL 暴露在 Document 的 Value 上。
    if (best.isEmpty()) {
        IUIAutomationCondition *docCond = nullptr;
        VARIANT var;
        VariantInit(&var);
        var.vt = VT_I4;
        var.lVal = UIA_DocumentControlTypeId;
        if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, var, &docCond)) && docCond) {
            IUIAutomationElementArray *docs = nullptr;
            if (SUCCEEDED(root->FindAll(TreeScope_Descendants, docCond, &docs)) && docs) {
                int len = 0;
                docs->get_Length(&len);
                for (int i = 0; i < qMin(len, 6) && best.isEmpty(); ++i) {
                    IUIAutomationElement *el = nullptr;
                    if (FAILED(docs->GetElement(i, &el)) || !el)
                        continue;
                    VARIANT v;
                    VariantInit(&v);
                    if (SUCCEEDED(el->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v))) {
                        if (v.vt == VT_BSTR && v.bstrVal) {
                            const QString text = QString::fromWCharArray(v.bstrVal, int(SysStringLen(v.bstrVal))).trimmed();
                            if (text.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
                                || text.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))
                                best = text;
                        }
                        VariantClear(&v);
                    }
                    el->Release();
                }
                docs->Release();
            }
            docCond->Release();
        }
    }

    root->Release();
    return best;
}

bool waitForClose(HANDLE process, HWND hwnd, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (process && WaitForSingleObject(process, 30) == WAIT_OBJECT_0)
            return true;
        if (hwnd && !IsWindow(hwnd))
            return true;
        QThread::msleep(35);
    }
    if (process && WaitForSingleObject(process, 0) == WAIT_OBJECT_0)
        return true;
    if (hwnd && !IsWindow(hwnd))
        return true;
    return false;
}

struct EnforceOutcome {
    bool ok = false;
    QString message;
};

} // namespace

class GuardWorker : public QObject {
    Q_OBJECT
public:
    GuardWorker();
    ~GuardWorker() override;

    void initialize();
    void shutdown();
    void startSession(quint64 sessionId, const QString &taskName, const AppSettings &settings);
    void stopSession();
    void updatePolicy(quint64 sessionId, const QString &taskName, const AppSettings &settings);
    void trustCurrent(quint64 sessionId);
    void rejectCurrent(quint64 sessionId);
    void enforceTarget(quint64 sessionId, const GuardTarget &target);

signals:
    void sampleReady(const GuardSample &sample);
    void enforcementFinished(quint64 sessionId, bool ok, const QString &message);

private slots:
    void poll();

private:
    ForegroundInfo detectForeground();
    bool isDescendantOfGameLauncher(qint64 pid) const;
    QString buildPageSignature(const ForegroundInfo &fg) const;
    EnforceOutcome enforceProcessTarget(const GuardTarget &target, const ForegroundInfo &cur);
    bool closeBrowserTab(HWND hwnd, const QString &oldTitle, const QString &oldPageTitle);
    void logSample(const GuardSample &sample) const;

    QTimer *m_timer = nullptr;
    IUIAutomation *m_uia = nullptr;
    bool m_comInitialized = false;
    bool m_active = false;
    bool m_busy = false;
    quint64 m_sessionId = 0;
    QString m_taskName;
    AppSettings m_settings;
    TaskProfile m_profile;
    OfflineClassifier m_classifier;
    QStringList m_sessionSignatures;
    QStringList m_sessionProcs;
    QStringList m_rejectedSignatures;
    QStringList m_rejectedProcs;
    ForegroundInfo m_lastFg;
    // 弹窗出现后用户可能先点了弹窗，“当前前台”会变成番茄专注自身或空；
    // 记住最近一次触发分心/待确认/建议切换的目标，确保纠错或拒绝作用于真实的那个页面/应用。
    ForegroundInfo m_lastActionFg;
    GuardDecisionResult m_lastDecision;

    // UIA 缓存：避免每秒重复遍历浏览器控件树
    HWND m_lastUiaHwnd = nullptr;
    QString m_lastUiaTitle;
    QString m_lastUiaUrl;
    qint64 m_lastUiaMs = 0;

    // 前台进程缓存
    qint64 m_lastForegroundPid = -1;
    bool m_lastGameChild = false;
};

GuardWorker::GuardWorker()
{
    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    m_timer->setTimerType(Qt::CoarseTimer);
    connect(m_timer, &QTimer::timeout, this, &GuardWorker::poll);
}

GuardWorker::~GuardWorker()
{
    if (m_uia) {
        m_uia->Release();
        m_uia = nullptr;
    }
    if (m_comInitialized) {
        CoUninitialize();
        m_comInitialized = false;
    }
}

void GuardWorker::initialize()
{
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (hr == S_OK || hr == S_FALSE)
        m_comInitialized = true;
    if (!m_uia) {
        IUIAutomation *uia = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia)))) {
            m_uia = uia;
        }
    }
}

void GuardWorker::shutdown()
{
    m_active = false;
    if (m_timer)
        m_timer->stop();
    if (m_uia) {
        m_uia->Release();
        m_uia = nullptr;
    }
    if (m_comInitialized) {
        CoUninitialize();
        m_comInitialized = false;
    }
}

void GuardWorker::startSession(quint64 sessionId, const QString &taskName, const AppSettings &settings)
{
    m_sessionId = sessionId;
    m_taskName = taskName;
    m_settings = settings;
    m_profile = m_classifier.buildTaskProfile(taskName);
    m_classifier.setCustomRules(settings.trustedRules, settings.blockedRules);
    m_classifier.clearSessionTrust();
    m_classifier.clearSessionReject();
    m_sessionSignatures.clear();
    m_sessionProcs.clear();
    m_rejectedSignatures.clear();
    m_rejectedProcs.clear();
    m_lastActionFg = ForegroundInfo();
    m_lastUiaHwnd = nullptr;
    m_lastUiaTitle.clear();
    m_lastUiaUrl.clear();
    m_lastUiaMs = 0;
    m_lastForegroundPid = -1;
    m_lastGameChild = false;
    m_active = true;
    m_busy = false;
    m_timer->start();
    poll();
}

void GuardWorker::stopSession()
{
    m_active = false;
    m_busy = false;
    m_lastActionFg = ForegroundInfo();
    if (m_timer)
        m_timer->stop();
    m_classifier.clearSessionTrust();
    m_classifier.clearSessionReject();
    m_sessionSignatures.clear();
    m_sessionProcs.clear();
    m_rejectedSignatures.clear();
    m_rejectedProcs.clear();
}

void GuardWorker::updatePolicy(quint64 sessionId, const QString &taskName, const AppSettings &settings)
{
    if (sessionId != m_sessionId)
        return;
    const bool taskChanged = (taskName != m_taskName);
    m_taskName = taskName;
    m_settings = settings;
    m_profile = m_classifier.buildTaskProfile(taskName);
    m_classifier.setCustomRules(settings.trustedRules, settings.blockedRules);
    if (taskChanged) {
        // 切换了本轮用途：旧用途的临时信任/拒绝、提示状态全部失效。
        m_classifier.clearSessionTrust();
        m_classifier.clearSessionReject();
        m_sessionSignatures.clear();
        m_sessionProcs.clear();
        m_rejectedSignatures.clear();
        m_rejectedProcs.clear();
        m_lastActionFg = ForegroundInfo();
    }
    if (m_active)
        poll();
}

QString GuardWorker::buildPageSignature(const ForegroundInfo &fg) const
{
    QString pageTitle = fg.pageTitle;
    if (pageTitle.isEmpty())
        pageTitle = NetUtil::stripBrowserSuffix(fg.windowTitle, fg.processName);
    const QString page = pageTitle.normalized(QString::NormalizationForm_KC).toLower().simplified();
    return fg.host.toLower() + QLatin1Char('|') + page;
}

void GuardWorker::trustCurrent(quint64 sessionId)
{
    if (sessionId != m_sessionId)
        return;
    const ForegroundInfo &target = m_lastActionFg.processName.isEmpty() ? m_lastFg : m_lastActionFg;
    if (target.processName.isEmpty())
        return;
    const QString proc = target.processName.toLower();
    if (target.isBrowser) {
        const QString sig = buildPageSignature(target);
        if (!m_sessionSignatures.contains(sig))
            m_sessionSignatures << sig;
        m_rejectedSignatures.removeAll(sig);
    } else {
        if (!m_sessionProcs.contains(proc))
            m_sessionProcs << proc;
        m_rejectedProcs.removeAll(proc);
    }
    m_classifier.setSessionTrust(m_sessionSignatures, m_sessionProcs);
    m_classifier.setSessionReject(m_rejectedSignatures, m_rejectedProcs);
}

void GuardWorker::rejectCurrent(quint64 sessionId)
{
    if (sessionId != m_sessionId)
        return;
    const ForegroundInfo &target = m_lastActionFg.processName.isEmpty() ? m_lastFg : m_lastActionFg;
    if (target.processName.isEmpty())
        return;
    const QString proc = target.processName.toLower();
    if (target.isBrowser) {
        const QString sig = buildPageSignature(target);
        if (!m_rejectedSignatures.contains(sig))
            m_rejectedSignatures << sig;
        m_sessionSignatures.removeAll(sig);
    } else {
        if (!m_rejectedProcs.contains(proc))
            m_rejectedProcs << proc;
        m_sessionProcs.removeAll(proc);
    }
    m_classifier.setSessionTrust(m_sessionSignatures, m_sessionProcs);
    m_classifier.setSessionReject(m_rejectedSignatures, m_rejectedProcs);
}

bool GuardWorker::isDescendantOfGameLauncher(qint64 pid) const
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;

    struct ParentInfo {
        qint64 ppid = 0;
        QString name;
    };
    QHash<qint64, ParentInfo> map;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            ParentInfo pi;
            pi.ppid = qint64(pe.th32ParentProcessID);
            pi.name = QString::fromWCharArray(pe.szExeFile).toLower();
            map.insert(qint64(pe.th32ProcessID), pi);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    qint64 cur = pid;
    for (int depth = 0; depth < 10; ++depth) {
        const auto it = map.constFind(cur);
        if (it == map.constEnd())
            break;
        if (OfflineClassifier::isGameLauncher(it->name))
            return true;
        if (it->ppid <= 0 || it->ppid == cur)
            break;
        cur = it->ppid;
    }
    return false;
}

ForegroundInfo GuardWorker::detectForeground()
{
    ForegroundInfo fg;
    HWND hwnd = GetForegroundWindow();
    if (!hwnd || !IsWindow(hwnd))
        return fg;
    fg.hwnd = reinterpret_cast<quintptr>(hwnd);

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    fg.pid = qint64(pid);

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProc) {
        fg.processName = queryFullProcessName(hProc);
        CloseHandle(hProc);
    } else {
        // 提权窗口只拿得到 PID，仍可保守地显示为“未识别进程”。
        fg.processName.clear();
    }

    const int titleLen = GetWindowTextLengthW(hwnd);
    if (titleLen > 0) {
        QVector<wchar_t> buf(titleLen + 2, 0);
        const int copied = GetWindowTextW(hwnd, buf.data(), titleLen + 1);
        fg.windowTitle = QString::fromWCharArray(buf.constData(), copied).trimmed();
    }
    if (fg.processName.isEmpty()) {
        fg.windowTitle.clear();
        return fg;
    }

    if (OfflineClassifier::isBrowserProcess(fg.processName)) {
        fg.isBrowser = true;
        fg.pageTitle = NetUtil::stripBrowserSuffix(fg.windowTitle, fg.processName);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const bool needQuery = (hwnd != m_lastUiaHwnd) || (fg.pageTitle != m_lastUiaTitle) || (now - m_lastUiaMs > 5000);
        if (needQuery) {
            m_lastUiaUrl = queryBrowserUrl(m_uia, hwnd);
            m_lastUiaHwnd = hwnd;
            m_lastUiaTitle = fg.pageTitle;
            m_lastUiaMs = now;
        }
        fg.url = m_lastUiaUrl;
        if (!fg.url.isEmpty()) {
            NetUtil::parseUrl(fg.url, &fg.host, &fg.path, &fg.query);
            fg.urlFromUia = !fg.host.isEmpty();
        }
        if (fg.host.isEmpty())
            fg.host = NetUtil::inferHostFromTitle(fg.pageTitle).toLower();
    } else {
        if (qint64(pid) != m_lastForegroundPid) {
            m_lastForegroundPid = qint64(pid);
            m_lastGameChild = isDescendantOfGameLauncher(qint64(pid));
        }
        fg.gameChild = m_lastGameChild;
    }
    return fg;
}

void GuardWorker::poll()
{
    if (!m_active || m_busy)
        return;
    const ForegroundInfo fg = detectForeground();
    const GuardDecisionResult result = m_classifier.classify(fg, m_profile);
    m_lastFg = fg;
    if (result.decision == GuardDecision::Distract
        || result.decision == GuardDecision::Ambiguous
        || result.decision == GuardDecision::OtherSubject) {
        m_lastActionFg = fg;
    }
    m_lastDecision = result;

    GuardSample s;
    s.sessionId = m_sessionId;
    s.hwnd = fg.hwnd;
    s.pid = fg.pid;
    s.processName = fg.processName;
    s.windowTitle = fg.windowTitle;
    s.pageTitle = fg.pageTitle;
    s.host = fg.host;
    s.url = fg.url;
    s.isBrowser = fg.isBrowser;
    s.urlFromUia = fg.urlFromUia;
    s.decision = result.decision;
    s.category = result.category;
    s.reason = result.reason;
    s.suggestedTask = result.suggestedTask;
    s.suggestedLabel = result.suggestedLabel;
    logSample(s);
    emit sampleReady(s);
}

void GuardWorker::logSample(const GuardSample &sample) const
{
    static const QString logPath = qEnvironmentVariable("TOMATO_GUARD_LOG");
    if (logPath.isEmpty())
        return;
    QFile f(logPath);
    if (!f.open(QIODevice::Append | QIODevice::Text))
        return;
    const QString line = QStringLiteral("%1\t%2\t%3\tuia=%4\t%5\t%6\t%7\t%8\n")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")))
                             .arg(sample.processName)
                             .arg(sample.windowTitle)
                             .arg(sample.urlFromUia ? 1 : 0)
                             .arg(sample.url)
                             .arg(sample.host)
                             .arg(sample.decision == GuardDecision::Distract ? QStringLiteral("DISTRACT")
                                      : sample.decision == GuardDecision::Relevant ? QStringLiteral("RELEVANT")
                                      : sample.decision == GuardDecision::Ambiguous ? QStringLiteral("AMBIGUOUS")
                                      : sample.decision == GuardDecision::OtherSubject ? QStringLiteral("OTHER_SUBJECT")
                                                                                  : QStringLiteral("NEUTRAL"))
                             .arg(sample.reason);
    f.write(line.toUtf8());
    f.flush();
}

bool GuardWorker::closeBrowserTab(HWND hwnd, const QString &oldTitle, const QString &oldPageTitle)
{
    if (GetForegroundWindow() != hwnd)
        return false;

    auto changed = [&]() -> bool {
        if (!IsWindow(hwnd))
            return true;
        const int len = GetWindowTextLengthW(hwnd);
        QString title;
        if (len > 0) {
            QVector<wchar_t> buf(len + 2, 0);
            const int copied = GetWindowTextW(hwnd, buf.data(), len + 1);
            title = QString::fromWCharArray(buf.constData(), copied).trimmed();
        }
        const QString page = NetUtil::stripBrowserSuffix(title, QString());
        if (!oldPageTitle.isEmpty() && !page.isEmpty())
            return page != oldPageTitle;
        return title != oldTitle;
    };

    INPUT in[4]{};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_CONTROL;
    in[1].type = INPUT_KEYBOARD;
    in[1].ki.wVk = 'W';
    in[2].type = INPUT_KEYBOARD;
    in[2].ki.wVk = 'W';
    in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].type = INPUT_KEYBOARD;
    in[3].ki.wVk = VK_CONTROL;
    in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 500) {
        if (changed())
            return true;
        QThread::msleep(35);
    }

    // 某些环境会忽略 SendInput，退回到 keybd_event 再试一次。
    keybd_event(VK_CONTROL, 0, 0, 0);
    keybd_event('W', 0, 0, 0);
    keybd_event('W', 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
    timer.restart();
    while (timer.elapsed() < 450) {
        if (changed())
            return true;
        QThread::msleep(35);
    }
    return changed();
}

EnforceOutcome GuardWorker::enforceProcessTarget(const GuardTarget &target, const ForegroundInfo &cur)
{
    EnforceOutcome out;
    if (cur.pid == 0) {
        out.ok = true;
        out.message = QStringLiteral("已离开干扰应用，无需关闭");
        return out;
    }
    if (OfflineClassifier::isProtectedProcess(target.processName) || target.processName.isEmpty()) {
        out.ok = false;
        out.message = QStringLiteral("该窗口受系统保护，未执行关闭");
        return out;
    }

    const DWORD pid = DWORD(target.pid);
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    if (!hProc)
        hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!hProc) {
        out.ok = false;
        out.message = QStringLiteral("权限不足，无法关闭该应用，请手动关闭");
        return out;
    }

    HWND hwnd = reinterpret_cast<HWND>(target.hwnd);
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    bool closed = waitForClose(hProc, hwnd, 650);

    if (!closed && target.allowForceKill) {
        // 只有游戏、影音、社交这类无文档编辑风险的应用才会在宽限期后被强制结束。
        DWORD fgPid = 0;
        HWND fg = GetForegroundWindow();
        if (fg)
            GetWindowThreadProcessId(fg, &fgPid);
        if (fgPid != pid) {
            closed = true;
            out.message = QStringLiteral("已离开干扰应用，无需关闭");
        } else {
            if (TerminateProcess(hProc, 1)) {
                waitForClose(hProc, nullptr, 450);
                closed = true;
                out.message = QStringLiteral("已关闭干扰应用，回到专注吧");
            }
        }
    } else if (closed) {
        out.message = QStringLiteral("干扰应用已关闭，回到专注吧");
    }

    CloseHandle(hProc);
    out.ok = closed;
    if (!closed)
        out.message = QStringLiteral("该应用未响应关闭请求，请手动关闭（不会强制结束，以免丢失未保存内容）");
    return out;
}

void GuardWorker::enforceTarget(quint64 sessionId, const GuardTarget &target)
{
    if (sessionId != m_sessionId) {
        emit enforcementFinished(sessionId, true, QStringLiteral("会话已切换，无需关闭"));
        return;
    }
    m_busy = true;
    if (m_timer)
        m_timer->stop();

    const ForegroundInfo cur = detectForeground();
    EnforceOutcome outcome;

    if (target.isBrowser) {
        const QString curPage = cur.pageTitle.isEmpty() ? NetUtil::stripBrowserSuffix(cur.windowTitle, cur.processName) : cur.pageTitle;
        const QString oldPage = target.pageTitle;
        const QString a = curPage.normalized(QString::NormalizationForm_KC).toLower().simplified();
        const QString b = oldPage.normalized(QString::NormalizationForm_KC).toLower().simplified();
        const bool stillSameTab = cur.isBrowser && cur.hwnd == target.hwnd
            && (a == b || (a.isEmpty() && b.isEmpty() && cur.windowTitle == target.windowTitle));
        if (!stillSameTab) {
            outcome.ok = true;
            outcome.message = QStringLiteral("已离开干扰页面，无需关闭");
        } else {
            const bool closed = closeBrowserTab(reinterpret_cast<HWND>(cur.hwnd), cur.windowTitle, curPage);
            outcome.ok = closed;
            outcome.message = closed ? QStringLiteral("已关闭干扰标签页，回到专注吧")
                                     : QStringLiteral("无法自动关闭该标签页，请手动关闭");
        }
    } else {
        if (cur.pid != target.pid) {
            outcome.ok = true;
            outcome.message = QStringLiteral("已离开干扰应用，无需关闭");
        } else {
            outcome = enforceProcessTarget(target, cur);
        }
    }

    m_busy = false;
    if (m_active && m_timer)
        m_timer->start();
    emit enforcementFinished(sessionId, outcome.ok, outcome.message);
}

/* ========================================================================== */
/* GuardSample helpers                                                        */
/* ========================================================================== */

QString GuardSample::foregroundLine() const
{
    if (isBrowser) {
        QString page = pageTitle;
        if (page.isEmpty())
            page = windowTitle;
        const QString site = host.isEmpty() ? QString() : NetUtil::siteDisplayName(host);
        if (site.isEmpty())
            return page;
        if (page.isEmpty())
            return site;
        return page + QStringLiteral("  ·  ") + site;
    }
    if (windowTitle.isEmpty())
        return processName;
    return windowTitle;
}

QString GuardSample::displayForPopup() const
{
    if (isBrowser) {
        const QString site = host.isEmpty() ? QString() : NetUtil::siteDisplayName(host);
        const QString page = pageTitle.isEmpty() ? windowTitle : pageTitle;
        if (site.isEmpty())
            return page;
        if (page.isEmpty())
            return site;
        return site + QStringLiteral(" · ") + page;
    }
    if (windowTitle.isEmpty())
        return processName;
    return processName + QStringLiteral(" · ") + windowTitle;
}

/* ========================================================================== */
/* GuardService                                                               */
/* ========================================================================== */

GuardService::GuardService(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<GuardSample>("GuardSample");
    m_worker = new GuardWorker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &GuardWorker::sampleReady, this, &GuardService::sampleReady);
    connect(m_worker, &GuardWorker::enforcementFinished, this, &GuardService::enforcementFinished);
    m_thread.start();
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w]() { w->initialize(); }, Qt::QueuedConnection);
}

GuardService::~GuardService()
{
    if (m_thread.isRunning()) {
        GuardWorker *w = m_worker;
        QMetaObject::invokeMethod(w, [w]() { w->shutdown(); }, Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait(4000);
    }
}

void GuardService::startSession(quint64 sessionId, const QString &taskName, const AppSettings &settings)
{
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w, sessionId, taskName, settings]() {
        w->startSession(sessionId, taskName, settings);
    }, Qt::QueuedConnection);
}

void GuardService::stopSession()
{
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w]() { w->stopSession(); }, Qt::QueuedConnection);
}

void GuardService::updatePolicy(quint64 sessionId, const QString &taskName, const AppSettings &settings)
{
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w, sessionId, taskName, settings]() {
        w->updatePolicy(sessionId, taskName, settings);
    }, Qt::QueuedConnection);
}

void GuardService::trustCurrent(quint64 sessionId)
{
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w, sessionId]() { w->trustCurrent(sessionId); }, Qt::QueuedConnection);
}

void GuardService::rejectCurrent(quint64 sessionId)
{
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w, sessionId]() { w->rejectCurrent(sessionId); }, Qt::QueuedConnection);
}

void GuardService::enforceTarget(quint64 sessionId, const GuardTarget &target)
{
    GuardWorker *w = m_worker;
    QMetaObject::invokeMethod(w, [w, sessionId, target]() { w->enforceTarget(sessionId, target); }, Qt::QueuedConnection);
}

#include "guard_service.moc"