#include "models.h"

#include <QCryptographicHash>
#include <QJsonValue>
#include <QtMath>

namespace {

struct NamedColor {
    const char *needle;
    const char *hex;
};

const NamedColor kKeywordColors[] = {
    {"学习", "#E55743"}, {"自习", "#E55743"}, {"专注", "#E55743"},
    {"学数学", "#4F7CAC"}, {"数学", "#4F7CAC"}, {"高数", "#4F7CAC"}, {"高等数学", "#4F7CAC"},
    {"线代", "#4F7CAC"}, {"线性代数", "#4F7CAC"}, {"概率", "#4F7CAC"}, {"概率论", "#4F7CAC"},
    {"学英语", "#4E9A76"}, {"英语", "#4E9A76"}, {"英文", "#4E9A76"}, {"背单词", "#4E9A76"},
    {"单词", "#4E9A76"}, {"雅思", "#4E9A76"}, {"托福", "#4E9A76"}, {"四六级", "#4E9A76"},
    {"四级", "#4E9A76"}, {"六级", "#4E9A76"},
    {"写代码", "#7B61A8"}, {"代码", "#7B61A8"}, {"编程", "#7B61A8"}, {"算法", "#7B61A8"}, {"开发", "#7B61A8"},
    {"读论文", "#D7953B"}, {"论文", "#D7953B"}, {"文献", "#D7953B"},
    {"备考", "#2F9A9A"}, {"考研", "#2F9A9A"}, {"复习", "#2F9A9A"}, {"考试", "#2F9A9A"},
};

const char *kExtraPalette[] = {
    "#D66A8E", "#8A6F4D", "#C05A3E", "#7A8F3A",
    "#9C5BA8", "#3E7C8C", "#B36B3F", "#A44A3F",
};

const char *kDayNames[] = {"", "周一", "周二", "周三", "周四", "周五", "周六", "周日"};

} // namespace

QJsonObject SessionRecord::toJson() const
{
    QJsonObject obj;
    obj.insert("id", id);
    obj.insert("name", name);
    obj.insert("start", start.toString(Qt::ISODateWithMs));
    obj.insert("end", end.toString(Qt::ISODateWithMs));
    obj.insert("seconds", seconds);
    obj.insert("distractSeconds", distractSeconds);
    obj.insert("completed", completed);
    return obj;
}

SessionRecord SessionRecord::fromJson(const QJsonObject &obj)
{
    SessionRecord rec;
    rec.id = obj.value("id").toString();
    rec.name = obj.value("name").toString();
    rec.start = QDateTime::fromString(obj.value("start").toString(), Qt::ISODateWithMs);
    rec.end = QDateTime::fromString(obj.value("end").toString(), Qt::ISODateWithMs);
    rec.seconds = obj.value("seconds").toInt();
    rec.distractSeconds = obj.value("distractSeconds").toInt();
    rec.completed = obj.value("completed").toBool(false);
    if (rec.name.trimmed().isEmpty())
        rec.name = QStringLiteral("学习");
    return rec;
}

namespace Model {

QString normalizeTaskName(const QString &raw)
{
    QString s = raw;
    s.replace(QChar(0x3000), QLatin1Char(' '));
    s = s.simplified();
    if (s.isEmpty())
        return QStringLiteral("学习");
    if (s.size() > 24)
        s = s.left(24);
    return s;
}

QColor colorForTask(const QString &rawName)
{
    const QString name = normalizeTaskName(rawName);

    for (const NamedColor &entry : kKeywordColors) {
        if (name == QString::fromUtf8(entry.needle))
            return QColor(QString::fromLatin1(entry.hex));
    }

    // 稳定散列：同一个名字永远得到同一种颜色，自定义名称也能在饼图里区分。
    const QByteArray hash = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Md5);
    const int index = static_cast<unsigned char>(hash.at(0)) % static_cast<int>(sizeof(kExtraPalette) / sizeof(kExtraPalette[0]));
    return QColor(QString::fromLatin1(kExtraPalette[index]));
}

QString colorHexForTask(const QString &rawName)
{
    return colorForTask(rawName).name(QColor::HexRgb);
}

QVector<QColor> taskPalette()
{
    QVector<QColor> colors;
    colors << QColor("#E55743") << QColor("#4F7CAC") << QColor("#4E9A76")
           << QColor("#7B61A8") << QColor("#D7953B") << QColor("#2F9A9A");
    for (const char *hex : kExtraPalette)
        colors << QColor(QString::fromLatin1(hex));
    return colors;
}

QString formatClock(qint64 milliseconds)
{
    const qint64 totalSec = (qMax<qint64>(0, milliseconds) + 999) / 1000;
    const qint64 hours = totalSec / 3600;
    const qint64 minutes = (totalSec % 3600) / 60;
    const qint64 seconds = totalSec % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

QString formatMinutesSeconds(qint64 milliseconds)
{
    const qint64 totalSec = qMax<qint64>(0, milliseconds) / 1000;
    const qint64 minutes = totalSec / 60;
    const qint64 seconds = totalSec % 60;
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

QString formatDurationCn(int seconds)
{
    const int totalMin = qMax(0, seconds) / 60;
    if (totalMin <= 0)
        return seconds > 0 ? QStringLiteral("不足 1 分钟") : QStringLiteral("0 分钟");
    const int hours = totalMin / 60;
    const int minutes = totalMin % 60;
    if (hours > 0) {
        if (minutes > 0)
            return QStringLiteral("%1 小时 %2 分").arg(hours).arg(minutes);
        return QStringLiteral("%1 小时").arg(hours);
    }
    return QStringLiteral("%1 分钟").arg(minutes);
}

QString formatOverviewMinutes(int seconds)
{
    const int totalMin = qMax(0, seconds) / 60;
    // 三位数分钟（如 175 分钟）在窄窗口里会挤到相邻指标，达到 100 分钟起改用小时。
    if (totalMin < 100)
        return QStringLiteral("%1 分钟").arg(totalMin);
    return QStringLiteral("%1 小时").arg(totalMin / 60.0, 0, 'f', 1);
}

QString formatDistraction(int seconds)
{
    const int secs = qMax(0, seconds);
    const int minutes = secs / 60;
    const int rest = secs % 60;
    return QStringLiteral("%1:%2").arg(minutes).arg(rest, 2, 10, QLatin1Char('0'));
}

QString formatCenterNumber(int seconds)
{
    if (seconds >= 3600)
        return QString::number(seconds / 3600.0, 'f', 1);
    return QString::number(qMax(0, seconds) / 60);
}

QString formatCenterUnit(int seconds)
{
    return seconds >= 3600 ? QStringLiteral("小时") : QStringLiteral("分钟");
}

QString dayName(int dayOfWeek)
{
    if (dayOfWeek < 1 || dayOfWeek > 7)
        return QString();
    return QString::fromUtf8(kDayNames[dayOfWeek]);
}

QString formatDateCn(const QDate &date)
{
    return QStringLiteral("%1年%2月%3日 · %4")
        .arg(date.year())
        .arg(date.month())
        .arg(date.day())
        .arg(dayName(date.dayOfWeek()));
}

QString formatHeaderDate(const QDate &date)
{
    return QStringLiteral("%1月%2日 · %3")
        .arg(date.month())
        .arg(date.day())
        .arg(dayName(date.dayOfWeek()));
}

QString dateTimeMeta(const QDateTime &dt, bool withDate)
{
    if (!dt.isValid())
        return QString();
    if (!withDate)
        return dt.toString(QStringLiteral("HH:mm"));
    return QStringLiteral("%1月%2日 %3")
        .arg(dt.date().month())
        .arg(dt.date().day())
        .arg(dt.toString(QStringLiteral("HH:mm")));
}

QString shortTaskName(const QString &name, int maxChars)
{
    if (name.size() <= maxChars)
        return name;
    if (maxChars <= 1)
        return QStringLiteral("…");
    return name.left(maxChars - 1) + QStringLiteral("…");
}

QString decisionLabel(int decision)
{
    switch (decision) {
    case 0: return QStringLiteral("相关");
    case 2: return QStringLiteral("分心");
    case 3: return QStringLiteral("待确认");
    case 4: return QStringLiteral("待切换");
    default: return QStringLiteral("中性");
    }
}

QString decisionColor(int decision)
{
    switch (decision) {
    case 0: return QStringLiteral("#2F7350");
    case 2: return QStringLiteral("#C53B2B");
    case 3: return QStringLiteral("#B0781B");
    case 4: return QStringLiteral("#8B5CB8");
    default: return QStringLiteral("#8A7A70");
    }
}

} // namespace Model