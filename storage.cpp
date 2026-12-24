#include "storage.h"

#include <QDir>
#include <QFile>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace {

QStringList cleanedRules(const QStringList &input)
{
    QStringList out;
    for (QString rule : input) {
        rule = rule.trimmed().toLower();
        if (rule.isEmpty())
            continue;
        // 允许用户粘贴完整网址；存储时只保留域名/程序名即可。
        if (rule.contains(QStringLiteral("://"))) {
            const int scheme = rule.indexOf(QStringLiteral("://"));
            rule = rule.mid(scheme + 3);
            const int slash = rule.indexOf(QLatin1Char('/'));
            if (slash >= 0)
                rule = rule.left(slash);
        }
        while (rule.startsWith(QStringLiteral("*.")))
            rule = rule.mid(2);
        if (rule.startsWith(QStringLiteral("www.")))
            rule = rule.mid(4);
        rule = rule.trimmed();
        if (!rule.isEmpty() && !out.contains(rule))
            out << rule;
    }
    return out;
}

} // namespace

Storage::Storage()
{
    const QByteArray overrideDir = qgetenv("TOMATO_ALARM_DATA_DIR");
    if (!overrideDir.isEmpty()) {
        m_dir = QString::fromLocal8Bit(overrideDir);
    } else {
        // 便携模式：数据固定保存在软件根目录的 data 文件夹内，不写入系统盘用户目录，
        // 也不提供界面上更改数据目录的入口。
        m_dir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data"));
        // 首次升级时，如果旧版本在系统用户目录里有数据且新目录还没有数据，自动迁移一次。
        const QString legacy = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!legacy.isEmpty() && QDir::cleanPath(legacy) != QDir::cleanPath(m_dir)) {
            const QString newSettings = QDir(m_dir).filePath(QStringLiteral("settings.ini"));
            const QString newSessions = QDir(m_dir).filePath(QStringLiteral("sessions.json"));
            if (!QFile::exists(newSettings) && !QFile::exists(newSessions)) {
                QDir().mkpath(m_dir);
                for (const QString &name : {QStringLiteral("settings.ini"), QStringLiteral("sessions.json")}) {
                    const QString src = QDir(legacy).filePath(name);
                    const QString dst = QDir(m_dir).filePath(name);
                    if (QFile::exists(src) && !QFile::exists(dst))
                        QFile::copy(src, dst);
                }
            }
        }
    }
    QDir().mkpath(m_dir);
}

QString Storage::settingsPath() const
{
    return QDir(m_dir).filePath(QStringLiteral("settings.ini"));
}

QString Storage::sessionsPath() const
{
    return QDir(m_dir).filePath(QStringLiteral("sessions.json"));
}

AppSettings Storage::loadSettings() const
{
    AppSettings s;
    QSettings ini(settingsPath(), QSettings::IniFormat);
    s.defaultFocusMin = qBound(1, ini.value(QStringLiteral("timer/defaultFocusMin"), 25).toInt(), 180);
    s.warnMinutes = qBound(1, ini.value(QStringLiteral("guard/warnMinutes"), 5).toInt(), 30);
    s.guardEnabled = ini.value(QStringLiteral("guard/enabled"), true).toBool();
    s.minimizeToTray = ini.value(QStringLiteral("system/minimizeToTray"), true).toBool();
    s.closeToTray = ini.value(QStringLiteral("system/closeToTray"), true).toBool();
    s.soundEnabled = ini.value(QStringLiteral("timer/soundEnabled"), true).toBool();
    s.soundStyle = ini.value(QStringLiteral("timer/soundStyle"), QStringLiteral("celebrate")).toString().trimmed().toLower();
    if (s.soundStyle.isEmpty())
        s.soundStyle = QStringLiteral("celebrate");
    s.idleNudgeEnabled = ini.value(QStringLiteral("timer/idleNudgeEnabled"), true).toBool();
    s.idleNudgeMinutes = qBound(1, ini.value(QStringLiteral("timer/idleNudgeMinutes"), 3).toInt(), 30);
    s.guideSeen = ini.value(QStringLiteral("ui/guideSeen"), false).toBool();
    s.trustedRules = cleanedRules(ini.value(QStringLiteral("guard/trustedRules")).toStringList());
    s.blockedRules = cleanedRules(ini.value(QStringLiteral("guard/blockedRules")).toStringList());
    return s;
}

void Storage::saveSettings(const AppSettings &s) const
{
    QSettings ini(settingsPath(), QSettings::IniFormat);
    ini.setValue(QStringLiteral("timer/defaultFocusMin"), qBound(1, s.defaultFocusMin, 180));
    ini.setValue(QStringLiteral("timer/soundEnabled"), s.soundEnabled);
    ini.setValue(QStringLiteral("timer/soundStyle"), s.soundStyle);
    ini.setValue(QStringLiteral("timer/idleNudgeEnabled"), s.idleNudgeEnabled);
    ini.setValue(QStringLiteral("timer/idleNudgeMinutes"), qBound(1, s.idleNudgeMinutes, 30));
    ini.setValue(QStringLiteral("guard/warnMinutes"), qBound(1, s.warnMinutes, 30));
    ini.setValue(QStringLiteral("guard/enabled"), s.guardEnabled);
    ini.setValue(QStringLiteral("guard/trustedRules"), cleanedRules(s.trustedRules));
    ini.setValue(QStringLiteral("guard/blockedRules"), cleanedRules(s.blockedRules));
    ini.setValue(QStringLiteral("system/minimizeToTray"), s.minimizeToTray);
    ini.setValue(QStringLiteral("system/closeToTray"), s.closeToTray);
    ini.setValue(QStringLiteral("ui/guideSeen"), s.guideSeen);
    ini.sync();
}

QVector<SessionRecord> Storage::loadSessions() const
{
    QVector<SessionRecord> out;
    QFile file(sessionsPath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
        return out;

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return out;

    const QJsonArray arr = doc.object().value(QStringLiteral("sessions")).toArray();
    out.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        SessionRecord rec = SessionRecord::fromJson(v.toObject());
        if (rec.start.isValid() && rec.end.isValid() && rec.seconds > 0)
            out.append(rec);
    }
    return out;
}

void Storage::saveSessions(const QVector<SessionRecord> &sessions) const
{
    QJsonArray arr;
    for (const SessionRecord &rec : sessions)
        arr.append(rec.toJson());

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("sessions"), arr);

    QSaveFile file(sessionsPath());
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.commit();
}