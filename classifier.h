#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <memory>

enum class GuardDecision {
    Relevant = 0,
    Neutral = 1,
    Distract = 2,
    Ambiguous = 3,     // 疑似游戏/资源/下载等高风险内容，但不在内置名单中：先询问用户
    OtherSubject = 4   // 明确属于另一个学习方向：询问是否切换本轮用途
};

struct TaskProfile {
    QString name;
    QString normalized;
    QStringList concepts;
    QStringList customTokens;
    bool isGeneral = false;
    bool hasBuiltInConcept = false;

    bool wantsConcept(const QString &id) const { return concepts.contains(id); }
    bool hasAnyConcept(const QStringList &ids) const;
};

struct ForegroundInfo {
    quintptr hwnd = 0;
    qint64 pid = 0;
    QString processName;
    QString windowTitle;
    QString pageTitle;
    QString url;
    QString host;
    QString path;
    QString query;
    bool isBrowser = false;
    bool gameChild = false;
    bool urlFromUia = false;
};

struct GuardDecisionResult {
    GuardDecision decision = GuardDecision::Neutral;
    QString category;
    QString reason;
    QString suggestedTask;   // OtherSubject：建议切换成的用途名称，如“学数学”
    QString suggestedLabel;  // OtherSubject：检测到的学科名称，如“数学”
};

namespace NetUtil {

QString stripBrowserSuffix(const QString &windowTitle, const QString &processName);
QString inferHostFromTitle(const QString &pageTitle);
bool parseUrl(const QString &raw, QString *host, QString *path, QString *query);
bool hostMatches(const QString &host, const QString &domain);
QString urlDecodedPath(const QString &path);
QString siteDisplayName(const QString &host);

} // namespace NetUtil

class OfflineClassifier {
public:
    OfflineClassifier();
    ~OfflineClassifier();

    void setCustomRules(const QStringList &trustedRules, const QStringList &blockedRules);
    void setSessionTrust(const QStringList &pageSignatures, const QStringList &trustedProcesses);
    void clearSessionTrust();
    void setSessionReject(const QStringList &pageSignatures, const QStringList &rejectedProcesses);
    void clearSessionReject();

    TaskProfile buildTaskProfile(const QString &taskName) const;
    GuardDecisionResult classify(const ForegroundInfo &fg, const TaskProfile &profile) const;

    static bool isBrowserProcess(const QString &processName);
    static bool isGameLauncher(const QString &processName);
    static bool isProtectedProcess(const QString &processName);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};