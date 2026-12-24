#pragma once

#include <QColor>
#include <QDate>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

struct SessionRecord {
    QString id;
    QString name;
    QDateTime start;
    QDateTime end;
    int seconds = 0;
    int distractSeconds = 0;
    bool completed = false;

    QJsonObject toJson() const;
    static SessionRecord fromJson(const QJsonObject &obj);
};

struct AppSettings {
    int defaultFocusMin = 25;
    int warnMinutes = 5;
    bool guardEnabled = true;
    bool minimizeToTray = true;
    bool closeToTray = true;
    bool soundEnabled = true;
    QString soundStyle = QStringLiteral("celebrate"); // 完成提示音风格：celebrate/chime/marimba/drop/musicbox
    bool idleNudgeEnabled = true;                     // 静止画面提醒（专注时长时间停在同一画面）
    int idleNudgeMinutes = 3;                         // 静止多久后提醒（1-30 分钟）
    bool guideSeen = false;
    QStringList trustedRules;
    QStringList blockedRules;
};

namespace Model {

QString normalizeTaskName(const QString &raw);
QColor colorForTask(const QString &rawName);
QString colorHexForTask(const QString &rawName);
QVector<QColor> taskPalette();

QString formatClock(qint64 milliseconds);        // 05:00 / 1:05:00
QString formatDurationCn(int seconds);           // 25 分钟 / 1 小时 5 分
QString formatOverviewMinutes(int seconds);      // 99 分钟以内用分钟，否则 2.9 小时
QString formatDistraction(int seconds);          // 0:45 / 1 分 20 秒
QString formatCenterNumber(int seconds);         // "85" / "1.4"
QString formatCenterUnit(int seconds);           // "分钟" / "小时"
QString formatMinutesSeconds(qint64 millis);     // 05:00 (floor)

QString dayName(int dayOfWeek);
QString formatDateCn(const QDate &date);
QString formatHeaderDate(const QDate &date);
QString dateTimeMeta(const QDateTime &dt, bool withDate = true);
QString shortTaskName(const QString &name, int maxChars = 10);

QString decisionLabel(int decision);             // 相关 / 中性 / 分心 / 待确认 / 待切换
QString decisionColor(int decision);

} // namespace Model