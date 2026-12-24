#include "sound.h"

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QTextStream>
#include <QVector>
#include <QtMath>

#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {

constexpr int kRate = 44100;
constexpr double kPi = 3.14159265358979323846;

struct Partial {
    double ratio;
    double gain;
    double extraDecay;
};

// 通用泛音叠加合成：env = attack * exp(-decay * t)，再叠上几组非整数倍泛音。
void addVoice(QVector<float> &buf, double start, double dur, double freq, double amp,
              double decay, double attack, const QVector<Partial> &partials, double fadeOutSec)
{
    const int i0 = qRound(start * kRate);
    const int n = qRound(dur * kRate);
    for (int i = 0; i < n; ++i) {
        const int idx = i0 + i;
        if (idx < 0 || idx >= buf.size())
            break;
        const double t = double(i) / kRate;
        const double atk = attack > 0.0 ? qMin(1.0, t / attack) : 1.0;
        const double tail = fadeOutSec > 0.0 ? qMin(1.0, qMax(0.0, (dur - t) / fadeOutSec)) : 1.0;
        double s = 0.0;
        for (const Partial &p : partials) {
            const double f = freq * p.ratio;
            if (f >= kRate * 0.46)
                continue;
            s += p.gain * qExp(-(decay + p.extraDecay) * t) * qSin(2.0 * kPi * f * t);
        }
        buf[idx] += float(amp * atk * tail * s);
    }
}

// 钟 / 风铃：带非谐波泛音，余韵较长。
void addBell(QVector<float> &buf, double start, double dur, double freq, double amp, double decay)
{
    // 2.76 与 5.40 是非谐波泛音（金属/玻璃感），增益按频率递减避免刺耳。
    static const QVector<Partial> parts = {
        {1.0, 1.00, 0.0}, {2.0, 0.28, 0.8}, {2.76, 0.22, 0.4},
        {5.40, 0.10, 2.6}, {8.93, 0.04, 4.5},
    };
    addVoice(buf, start, dur, freq, amp, decay, 0.005, parts, 0.12);
}

// 木琴：泛音少、衰减快，温暖有敲击感。
void addMarimba(QVector<float> &buf, double start, double dur, double freq, double amp, double decay)
{
    static const QVector<Partial> parts = {
        {1.0, 1.00, 0.0}, {3.98, 0.28, 1.8}, {9.90, 0.07, 3.4},
    };
    addVoice(buf, start, dur, freq, amp, decay, 0.003, parts, 0.08);
}

// 八音盒：高频、清脆、带一点金属齿音。
void addMusicBox(QVector<float> &buf, double start, double dur, double freq, double amp, double decay)
{
    static const QVector<Partial> parts = {
        {1.0, 1.00, 0.0}, {2.0, 0.42, 0.5}, {3.01, 0.20, 1.3}, {4.21, 0.09, 2.6},
    };
    addVoice(buf, start, dur, freq, amp, decay, 0.003, parts, 0.10);
}

// 柔和垫音：慢起音，用来托住和弦。
void addSoft(QVector<float> &buf, double start, double dur, double freq, double amp, double decay)
{
    static const QVector<Partial> parts = {
        {1.0, 1.00, 0.0}, {2.0, 0.22, 0.3}, {3.0, 0.06, 0.6},
    };
    addVoice(buf, start, dur, freq, amp, decay, 0.045, parts, 0.30);
}

// 水滴：频率快速上滑 + 指数衰减。
void addDrop(QVector<float> &buf, double start, double dur, double f0, double f1, double amp)
{
    const int i0 = qRound(start * kRate);
    const int n = qRound(dur * kRate);
    double phase = 0.0;
    for (int i = 0; i < n; ++i) {
        const int idx = i0 + i;
        if (idx < 0 || idx >= buf.size())
            break;
        const double t = double(i) / kRate;
        const double u = qMin(1.0, t / 0.075);
        const double ease = 1.0 - (1.0 - u) * (1.0 - u); // ease-out：先快后慢
        const double f = f0 + (f1 - f0) * ease;
        phase += 2.0 * kPi * f / kRate;
        const double atk = qMin(1.0, t / 0.004);
        const double env = atk * qExp(-t * 15.0);
        const double tail = qMin(1.0, qMax(0.0, (dur - t) / 0.03));
        buf[idx] += float(amp * env * tail * (qSin(phase) + 0.16 * qSin(2.0 * phase)));
    }
}

// 轻量回声：给旋律一点空间感。
void applyEcho(QVector<float> &buf, double delaySec, double gain, int taps)
{
    const QVector<float> dry = buf;
    const int delay = qRound(delaySec * kRate);
    for (int tap = 1; tap <= taps; ++tap) {
        const int shift = delay * tap;
        const float g = float(qPow(gain, tap));
        for (int i = 0; i + shift < buf.size(); ++i)
            buf[i + shift] += dry[i] * g;
    }
}

void trimTail(QVector<float> &buf)
{
    int last = 0;
    for (int i = buf.size() - 1; i >= 0; --i) {
        if (qAbs(buf[i]) > 0.0008f) {
            last = i;
            break;
        }
    }
    buf.resize(qMin(buf.size(), last + 600));
}

QByteArray toWav(const QVector<float> &buf, double peak)
{
    float maxAbs = 0.0f;
    for (float s : buf)
        maxAbs = qMax(maxAbs, qAbs(s));
    const double gain = maxAbs > 1e-6f ? peak / double(maxAbs) : 0.0;

    const int n = buf.size();
    const quint32 dataBytes = quint32(n) * 2;
    QByteArray out;
    out.resize(44 + int(dataBytes));
    char *p = out.data();
    auto put32 = [&](int off, quint32 v) { std::memcpy(p + off, &v, 4); };
    auto put16 = [&](int off, quint16 v) { std::memcpy(p + off, &v, 2); };

    std::memcpy(p, "RIFF", 4);
    put32(4, 36 + dataBytes);
    std::memcpy(p + 8, "WAVEfmt ", 8);
    put32(16, 16);            // fmt chunk size
    put16(20, 1);             // PCM
    put16(22, 1);             // mono
    put32(24, kRate);
    put32(28, kRate * 2);     // byte rate
    put16(32, 2);             // block align
    put16(34, 16);            // bits per sample
    std::memcpy(p + 36, "data", 4);
    put32(40, dataBytes);

    auto *samples = reinterpret_cast<qint16 *>(p + 44);
    for (int i = 0; i < n; ++i) {
        const double v = qBound(-1.0, double(buf[i]) * gain, 1.0);
        samples[i] = qint16(v * 32767.0);
    }
    return out;
}

QByteArray renderCue(const QString &cue)
{
    QVector<float> buf(kRate * 32 / 10, 0.0f); // 3.2s 缓冲
    double peak = 0.8;

    if (cue == QStringLiteral("celebrate")) {
        // 上行琶音 + 高音亮铃 + 大三和弦垫底：欢快但有分寸。
        addBell(buf, 0.00, 0.95, 523.25, 0.52, 3.2);   // C5
        addMarimba(buf, 0.00, 0.45, 523.25, 0.34, 9.0);
        addBell(buf, 0.10, 0.95, 659.25, 0.56, 3.2);   // E5
        addMarimba(buf, 0.10, 0.45, 659.25, 0.35, 9.0);
        addBell(buf, 0.20, 0.95, 783.99, 0.58, 3.2);   // G5
        addMarimba(buf, 0.20, 0.45, 783.99, 0.36, 9.0);
        addBell(buf, 0.32, 1.10, 1046.50, 0.66, 2.6);  // C6
        addBell(buf, 0.46, 1.30, 1318.51, 0.52, 2.2);  // E6
        addBell(buf, 0.46, 1.40, 1567.98, 0.40, 2.2);  // G6
        addBell(buf, 0.62, 1.50, 2093.00, 0.26, 2.6);  // C7
        addSoft(buf, 0.44, 1.90, 523.25, 0.15, 1.6);
        addSoft(buf, 0.44, 1.90, 659.25, 0.13, 1.6);
        addSoft(buf, 0.44, 1.90, 783.99, 0.11, 1.6);
        applyEcho(buf, 0.14, 0.20, 2);
        peak = 0.86;
    } else if (cue == QStringLiteral("chime")) {
        // 清脆风铃：三个高音由低到高轻响。
        addBell(buf, 0.00, 1.60, 1046.50, 0.60, 2.4);  // C6
        addBell(buf, 0.18, 1.50, 1318.51, 0.54, 2.4);  // E6
        addBell(buf, 0.40, 1.60, 1567.98, 0.58, 2.2);  // G6
        addBell(buf, 0.66, 1.40, 2093.00, 0.30, 2.8);  // C7
        applyEcho(buf, 0.16, 0.22, 2);
        peak = 0.80;
    } else if (cue == QStringLiteral("marimba")) {
        // 温暖木琴：短促明快的上行音阶。
        addSoft(buf, 0.00, 1.10, 261.63, 0.16, 3.0);   // C4 托底
        addMarimba(buf, 0.00, 0.70, 523.25, 0.62, 7.5); // C5
        addMarimba(buf, 0.12, 0.70, 659.25, 0.60, 7.5); // E5
        addMarimba(buf, 0.24, 0.75, 783.99, 0.62, 7.0); // G5
        addMarimba(buf, 0.38, 1.00, 1046.50, 0.72, 6.0); // C6
        addMarimba(buf, 0.54, 0.90, 1318.51, 0.52, 6.5); // E6
        applyEcho(buf, 0.13, 0.18, 2);
        peak = 0.80;
    } else if (cue == QStringLiteral("drop")) {
        // 清泉水滴：四声轻巧的“叮咚”。
        addDrop(buf, 0.00, 0.30, 620.0, 1320.0, 0.85);
        addDrop(buf, 0.30, 0.28, 880.0, 1750.0, 0.60);
        addDrop(buf, 0.60, 0.32, 520.0, 1080.0, 0.70);
        addDrop(buf, 0.92, 0.30, 760.0, 1500.0, 0.42);
        applyEcho(buf, 0.15, 0.20, 2);
        peak = 0.72;
    } else if (cue == QStringLiteral("musicbox")) {
        // 八音盒：轻盈的小旋律。
        addMusicBox(buf, 0.00, 1.00, 1046.50, 0.52, 3.8); // C6
        addMusicBox(buf, 0.12, 1.00, 1318.51, 0.50, 3.8); // E6
        addMusicBox(buf, 0.24, 1.00, 1567.98, 0.52, 3.8); // G6
        addMusicBox(buf, 0.36, 1.30, 2093.00, 0.56, 3.2); // C7
        addMusicBox(buf, 0.56, 1.10, 1567.98, 0.46, 3.8); // G6
        addMusicBox(buf, 0.68, 1.10, 1318.51, 0.44, 3.8); // E6
        addMusicBox(buf, 0.82, 1.40, 1046.50, 0.50, 3.4); // C6
        applyEcho(buf, 0.15, 0.24, 2);
        peak = 0.78;
    } else if (cue == QStringLiteral("nudge")) {
        // 静止画面提醒：柔和不催促的两声“叮—咚”。
        addSoft(buf, 0.00, 0.55, 783.99, 0.52, 6.0);
        addBell(buf, 0.00, 0.85, 783.99, 0.20, 4.0);
        addSoft(buf, 0.24, 0.75, 659.25, 0.52, 5.0);
        addBell(buf, 0.24, 1.00, 659.25, 0.18, 4.0);
        peak = 0.50;
    } else if (cue == QStringLiteral("warning")) {
        // 分心警告：清晰但不刺耳的双音两遍。
        addBell(buf, 0.00, 0.50, 659.25, 0.48, 5.0);
        addMarimba(buf, 0.00, 0.32, 659.25, 0.28, 10.0);
        addBell(buf, 0.16, 0.60, 523.25, 0.52, 5.0);
        addMarimba(buf, 0.16, 0.36, 523.25, 0.30, 10.0);
        addBell(buf, 0.42, 0.50, 659.25, 0.48, 5.0);
        addMarimba(buf, 0.42, 0.32, 659.25, 0.28, 10.0);
        addBell(buf, 0.58, 0.70, 523.25, 0.52, 4.5);
        addMarimba(buf, 0.58, 0.40, 523.25, 0.30, 10.0);
        peak = 0.72;
    } else if (cue == QStringLiteral("ask")) {
        // 待确认 / 建议切换：一声轻问。
        addBell(buf, 0.00, 0.80, 987.77, 0.38, 4.2); // B5
        addBell(buf, 0.16, 0.90, 783.99, 0.36, 4.2); // G5
        peak = 0.48;
    } else {
        // 未知 cue 回退到庆祝音。
        return renderCue(QStringLiteral("celebrate"));
    }

    trimTail(buf);
    return toWav(buf, peak);
}

QHash<QString, QByteArray> &cache()
{
    static QHash<QString, QByteArray> c;
    return c;
}

const QByteArray &cachedWav(const QString &cue)
{
    auto &c = cache();
    auto it = c.find(cue);
    if (it == c.end())
        it = c.insert(cue, renderCue(cue));
    return *it;
}

void playCue(const QString &cue)
{
    const QByteArray &wav = cachedWav(cue);
    if (wav.isEmpty())
        return;
    bool ok = false;
#ifdef Q_OS_WIN
    // SND_MEMORY 要求内存在播放期间保持有效：cache() 中的字节数组不会被释放。
    ok = ::PlaySoundW(reinterpret_cast<LPCWSTR>(wav.constData()), nullptr,
                      SND_MEMORY | SND_ASYNC | SND_NODEFAULT) != FALSE;
#endif
    // 仅在设置了调试环境变量时记录一行日志，默认完全静默。
    const QString logPath = qEnvironmentVariable("TOMATO_SOUND_LOG");
    if (!logPath.isEmpty()) {
        QFile f(logPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << QDateTime::currentDateTime().toString(Qt::ISODateWithMs)
               << " PLAY " << cue << " bytes=" << wav.size() << " ok=" << (ok ? 1 : 0) << "\n";
        }
    }
}

} // namespace

namespace Sound {

QStringList styleIds()
{
    return {QStringLiteral("celebrate"), QStringLiteral("chime"), QStringLiteral("marimba"),
            QStringLiteral("drop"), QStringLiteral("musicbox")};
}

QString styleLabel(const QString &id)
{
    if (id == QStringLiteral("chime"))
        return QStringLiteral("清脆风铃");
    if (id == QStringLiteral("marimba"))
        return QStringLiteral("温暖木琴");
    if (id == QStringLiteral("drop"))
        return QStringLiteral("清泉水滴");
    if (id == QStringLiteral("musicbox"))
        return QStringLiteral("八音盒");
    return QStringLiteral("庆祝和弦");
}

QString styleDesc(const QString &id)
{
    if (id == QStringLiteral("chime"))
        return QStringLiteral("三个高音由低到高轻响，清亮不吵");
    if (id == QStringLiteral("marimba"))
        return QStringLiteral("短促明快的木琴上行音，温暖有节奏感");
    if (id == QStringLiteral("drop"))
        return QStringLiteral("四声清泉滴水，安静、不打扰别人");
    if (id == QStringLiteral("musicbox"))
        return QStringLiteral("八音盒小旋律，轻快俏皮");
    return QStringLiteral("上行琶音加亮铃与和弦，庆祝感最强（默认）");
}

QString normalizeStyle(const QString &id)
{
    return styleIds().contains(id) ? id : QStringLiteral("celebrate");
}

QByteArray wavData(const QString &cue)
{
    return cachedWav(cue);
}

void playFinish(const QString &styleId)
{
    playCue(normalizeStyle(styleId));
}

void preview(const QString &styleId)
{
    playCue(normalizeStyle(styleId));
}

void playNudge()
{
    playCue(QStringLiteral("nudge"));
}

void playWarning()
{
    playCue(QStringLiteral("warning"));
}

void playAsk()
{
    playCue(QStringLiteral("ask"));
}

void stop()
{
#ifdef Q_OS_WIN
    ::PlaySoundW(nullptr, nullptr, 0);
#endif
}

void warmUp()
{
    for (const QString &id : styleIds())
        cachedWav(id);
    cachedWav(QStringLiteral("nudge"));
    cachedWav(QStringLiteral("warning"));
    cachedWav(QStringLiteral("ask"));
}

} // namespace Sound