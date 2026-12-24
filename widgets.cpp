#include "widgets.h"

#include "models.h"
#include "theme.h"

#include <QApplication>
#include <QCursor>
#include <QEnterEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyleOption>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QtMath>

/* ========================================================================== */
/* ElidedLabel                                                                */
/* ========================================================================== */

ElidedLabel::ElidedLabel(QWidget *parent)
    : QLabel(parent)
{
    setText(QString());
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setMinimumWidth(10);
}

void ElidedLabel::setFullText(const QString &text)
{
    if (m_fullText == text)
        return;
    m_fullText = text;
    QLabel::setText(text);
    setToolTip(text);
    updateGeometry();
    update();
}

QSize ElidedLabel::sizeHint() const
{
    const QFontMetrics fm(font());
    return QSize(fm.horizontalAdvance(m_fullText) + 4, fm.height() + 2);
}

QSize ElidedLabel::minimumSizeHint() const
{
    const QFontMetrics fm(font());
    return QSize(12, fm.height() + 2);
}

void ElidedLabel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setFont(font());
    p.setPen(palette().color(QPalette::WindowText));
    const QString shown = fontMetrics().elidedText(m_fullText, Qt::ElideRight, qMax(0, width()));
    p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, shown);
}

/* ========================================================================== */
/* ToggleSwitch                                                               */
/* ========================================================================== */

ToggleSwitch::ToggleSwitch(QWidget *parent)
    : QAbstractButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(46, 26);
    m_anim = new QPropertyAnimation(this, "knob", this);
    m_anim->setDuration(130);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        m_anim->stop();
        m_anim->setStartValue(m_knob);
        m_anim->setEndValue(on ? 1.0 : 0.0);
        m_anim->start();
    });
}

QSize ToggleSwitch::sizeHint() const
{
    return QSize(46, 26);
}

void ToggleSwitch::setKnob(qreal value)
{
    m_knob = qBound<qreal>(0.0, value, 1.0);
    update();
}

void ToggleSwitch::setCheckedInstant(bool on)
{
    m_anim->stop();
    {
        const QSignalBlocker blocker(this);
        setChecked(on);
    }
    setKnob(on ? 1.0 : 0.0);
}

void ToggleSwitch::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF track(0.5, 1.5, 45.0, 23.0);
    const QColor off(0xD8, 0xCB, 0xBF);
    const QColor on(0x3F, 0x7D, 0x5A);
    QColor bg(
        int(off.red() + (on.red() - off.red()) * m_knob),
        int(off.green() + (on.green() - off.green()) * m_knob),
        int(off.blue() + (on.blue() - off.blue()) * m_knob));
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(track, 11.5, 11.5);

    const qreal cx = 13.0 + m_knob * 20.0;
    const qreal cy = 13.0;
    p.setBrush(QColor(60, 30, 15, 34));
    p.drawEllipse(QPointF(cx, cy + 1.4), 10.0, 10.0);
    p.setBrush(QColor("#FFFDF9"));
    p.drawEllipse(QPointF(cx, cy), 10.0, 10.0);
}

/* ========================================================================== */
/* NumberStepper                                                              */
/* ========================================================================== */

NumberStepper::NumberStepper(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(38);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("stepperBox"));
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(frame);

    auto *lay = new QHBoxLayout(frame);
    lay->setContentsMargins(3, 2, 3, 2);
    lay->setSpacing(0);

    m_minus = new QPushButton(QStringLiteral("−"), frame);
    m_minus->setObjectName(QStringLiteral("stepperBtn"));
    m_minus->setFixedSize(32, 32);
    m_minus->setAutoRepeat(true);
    m_minus->setAutoRepeatDelay(350);
    m_minus->setAutoRepeatInterval(70);
    m_minus->setCursor(Qt::PointingHandCursor);

    m_spin = new QSpinBox(frame);
    m_spin->setObjectName(QStringLiteral("plainSpin"));
    m_spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_spin->setAlignment(Qt::AlignCenter);
    m_spin->setKeyboardTracking(false);
    m_spin->setAccelerated(true);
    m_spin->setFixedSize(96, 32);

    m_plus = new QPushButton(QStringLiteral("+"), frame);
    m_plus->setObjectName(QStringLiteral("stepperBtn"));
    m_plus->setFixedSize(32, 32);
    m_plus->setAutoRepeat(true);
    m_plus->setAutoRepeatDelay(350);
    m_plus->setAutoRepeatInterval(70);
    m_plus->setCursor(Qt::PointingHandCursor);

    lay->addWidget(m_minus);
    lay->addWidget(m_spin);
    lay->addWidget(m_plus);

    connect(m_minus, &QPushButton::clicked, this, [this]() {
        m_spin->setValue(m_spin->value() - m_spin->singleStep());
    });
    connect(m_plus, &QPushButton::clicked, this, [this]() {
        m_spin->setValue(m_spin->value() + m_spin->singleStep());
    });
    connect(m_spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &NumberStepper::valueChanged);
}

void NumberStepper::setRange(int minimum, int maximum)
{
    m_spin->setRange(minimum, maximum);
}

void NumberStepper::setSingleStep(int step)
{
    m_spin->setSingleStep(step);
}

void NumberStepper::setSuffix(const QString &suffix)
{
    m_spin->setSuffix(suffix);
}

int NumberStepper::value() const
{
    return m_spin->value();
}

void NumberStepper::setValue(int value)
{
    m_spin->setValue(value);
}

/* ========================================================================== */
/* TimerRing                                                                  */
/* ========================================================================== */

TimerRing::TimerRing(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(300, 300);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize TimerRing::sizeHint() const
{
    return QSize(300, 300);
}

void TimerRing::setData(qint64 remainingMs, qint64 totalMs, const QString &taskName, RingPhase phase, bool guardOn)
{
    m_remainingMs = qMax<qint64>(0, remainingMs);
    m_totalMs = qMax<qint64>(1, totalMs);
    m_taskName = taskName.trimmed().isEmpty() ? QStringLiteral("学习") : taskName.trimmed();
    m_phase = phase;
    m_guardOn = guardOn;
    update();
}

void TimerRing::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const QPointF c(width() / 2.0, height() / 2.0);
    const qreal outerRadius = qMin(width(), height()) / 2.0 - 28.0;
    const qreal thickness = 13.0;
    const qreal innerRadius = outerRadius - thickness - 8.0;

    // 内盘
    QColor innerFill("#FAF5EE");
    QColor innerBorder("#F0E6DB");
    QColor topColor("#96867B");
    QColor timeColor("#6F6057");
    QColor purposeColor("#85766B");
    QColor subColor("#9C8C81");
    QColor accent("#E55743");
    QString phaseText = QStringLiteral("准备开始");
    QString subText = QStringLiteral("点击下方按钮开始");

    switch (m_phase) {
    case RingPhase::Idle:
        break;
    case RingPhase::Running:
        accent = QColor("#E55743");
        topColor = QColor("#B55340");
        timeColor = Theme::ink();
        purposeColor = Theme::ink();
        subColor = QColor("#96867B");
        phaseText = m_guardOn ? QStringLiteral("专注中 · 守护开启") : QStringLiteral("专注中");
        subText = m_guardOn ? QStringLiteral("守护开启 · 保持专注") : QStringLiteral("保持节奏，稳住注意力");
        break;
    case RingPhase::Paused:
        accent = QColor("#D7953B");
        topColor = QColor("#9A6A18");
        timeColor = QColor("#5B4630");
        purposeColor = QColor("#5B4630");
        subColor = QColor("#9C8A72");
        phaseText = QStringLiteral("已暂停");
        subText = QStringLiteral("点击继续，回到节奏里");
        innerFill = QColor("#FBF4E8");
        innerBorder = QColor("#F0E2CC");
        break;
    case RingPhase::Warning:
        accent = QColor("#D93A2B");
        topColor = QColor("#C23A2A");
        timeColor = QColor("#C23A2A");
        purposeColor = QColor("#7B3B31");
        subColor = QColor("#B25A4C");
        phaseText = QStringLiteral("分心警告 · 计时暂停");
        subText = QStringLiteral("关闭干扰内容后自动恢复");
        innerFill = QColor("#FFF8F5");
        innerBorder = QColor("#F3D8D2");
        break;
    }

    p.setPen(QPen(innerBorder, 1.0));
    p.setBrush(innerFill);
    p.drawEllipse(c, innerRadius, innerRadius);

    // 轨道
    const QRectF arcRect(c.x() - outerRadius, c.y() - outerRadius, outerRadius * 2.0, outerRadius * 2.0);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor("#EFE4D8"), thickness, Qt::SolidLine, Qt::RoundCap));
    p.drawEllipse(c, outerRadius - thickness / 2.0, outerRadius - thickness / 2.0);

    const qreal progress = qBound<qreal>(0.0, qreal(m_totalMs - m_remainingMs) / qreal(m_totalMs), 1.0);
    if (m_phase != RingPhase::Idle) {
        p.setPen(QPen(accent, thickness, Qt::SolidLine, Qt::RoundCap));
        if (progress > 0.0008) {
            const int span = int(-progress * 360.0 * 16.0);
            p.drawArc(arcRect, 90 * 16, span);
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawEllipse(QPointF(c.x(), c.y() - (outerRadius - thickness / 2.0)), thickness / 2.0, thickness / 2.0);
        }
    }

    // 顶部阶段文字
    p.setFont(Theme::font(12, 600));
    p.setPen(topColor);
    p.drawText(QRectF(c.x() - 100, c.y() - 77, 200, 22), Qt::AlignCenter, phaseText);

    // 主时间
    QFont timeFont(QStringLiteral("Segoe UI"));
    timeFont.setPixelSize(54);
    timeFont.setWeight(QFont::Weight(700));
    p.setFont(timeFont);
    p.setPen(timeColor);
    p.drawText(QRectF(c.x() - 122, c.y() - 54, 244, 72), Qt::AlignCenter, Model::formatClock(m_remainingMs));

    // 用途名称
    p.setFont(Theme::font(15, 600));
    p.setPen(purposeColor);
    const QString task = QFontMetrics(p.font()).elidedText(m_taskName, Qt::ElideRight, 190);
    p.drawText(QRectF(c.x() - 96, c.y() + 22, 192, 26), Qt::AlignCenter, task);

    // 辅助状态
    p.setFont(Theme::font(11, 500));
    p.setPen(subColor);
    const QString sub = QFontMetrics(p.font()).elidedText(subText, Qt::ElideRight, 166);
    p.drawText(QRectF(c.x() - 84, c.y() + 53, 168, 20), Qt::AlignCenter, sub);
}

/* ========================================================================== */
/* DonutChart                                                                 */
/* ========================================================================== */

DonutChart::DonutChart(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(200, 200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
}

QSize DonutChart::sizeHint() const
{
    return QSize(220, 220);
}

void DonutChart::setSlices(const QVector<PieSlice> &slices)
{
    m_slices = slices;
    m_total = 0;
    for (const PieSlice &s : slices) {
        if (s.seconds > 0)
            m_total += s.seconds;
    }
    m_hover = -1;
    update();
}

void DonutChart::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const QPointF c(width() / 2.0, height() / 2.0);
    const qreal outer = qMin(width(), height()) / 2.0 - 10.0;
    if (outer <= 24.0)
        return;
    const qreal thickness = qBound<qreal>(21.0, outer * 0.27, 27.0);
    const qreal midRadius = outer - thickness / 2.0;

    QColor track("#EFE4D8");
    p.setPen(QPen(track, thickness, Qt::SolidLine, Qt::FlatCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, midRadius, midRadius);

    int positiveCount = 0;
    for (const PieSlice &s : m_slices) {
        if (s.seconds > 0)
            ++positiveCount;
    }

    if (m_total > 0) {
        const qreal gap = positiveCount > 1 ? 1.8 : 0.0;
        qreal cursor = 90.0;
        int drawn = 0;
        for (int i = 0; i < m_slices.size(); ++i) {
            const PieSlice &s = m_slices.at(i);
            if (s.seconds <= 0)
                continue;
            const qreal span = 360.0 * qreal(s.seconds) / qreal(m_total);
            const qreal drawSpan = qMax<qreal>(0.5, span - gap);
            const bool hovered = (i == m_hover);
            const qreal w = hovered ? thickness + 5.0 : thickness;
            QColor col = s.color;
            if (hovered)
                col = col.lighter(107);
            p.setPen(QPen(col, w, Qt::SolidLine, Qt::FlatCap));
            const int startAngle = int((cursor - gap / 2.0) * 16.0);
            const int sweep = int(-drawSpan * 16.0);
            p.drawArc(QRectF(c.x() - midRadius, c.y() - midRadius, midRadius * 2.0, midRadius * 2.0),
                      startAngle, sweep);
            cursor -= span;
            ++drawn;
        }
        Q_UNUSED(drawn);
    }

    // 圆环中心文字
    p.setFont(Theme::font(11, 500));
    p.setPen(QColor("#938378"));
    p.drawText(QRectF(c.x() - 70, c.y() - 48, 140, 18), Qt::AlignCenter, QStringLiteral("总专注"));

    p.setFont(Theme::font(27, 700));
    p.setPen(Theme::ink());
    const QString number = m_total > 0 ? Model::formatCenterNumber(m_total) : QStringLiteral("0");
    p.drawText(QRectF(c.x() - 80, c.y() - 25, 160, 38), Qt::AlignCenter, number);

    p.setFont(Theme::font(12, 500));
    p.setPen(QColor("#8F7F74"));
    const QString unit = m_total > 0 ? Model::formatCenterUnit(m_total) : QStringLiteral("分钟");
    p.drawText(QRectF(c.x() - 60, c.y() + 15, 120, 18), Qt::AlignCenter, unit);
}

int DonutChart::sliceAt(const QPointF &pos) const
{
    if (m_total <= 0)
        return -1;
    const QPointF c(width() / 2.0, height() / 2.0);
    const qreal outer = qMin(width(), height()) / 2.0 - 10.0;
    const qreal thickness = qBound<qreal>(21.0, outer * 0.27, 27.0);
    const qreal dx = pos.x() - c.x();
    const qreal dy = pos.y() - c.y();
    const qreal r = std::hypot(dx, dy);
    if (r < outer - thickness - 6.0 || r > outer + 6.0)
        return -1;
    qreal angle = qRadiansToDegrees(std::atan2(-dy, dx));
    if (angle < 0)
        angle += 360.0;
    qreal rel = std::fmod(90.0 - angle + 720.0, 360.0);
    qreal acc = 0.0;
    for (int i = 0; i < m_slices.size(); ++i) {
        if (m_slices.at(i).seconds <= 0)
            continue;
        const qreal span = 360.0 * qreal(m_slices.at(i).seconds) / qreal(m_total);
        if (rel >= acc && rel < acc + span)
            return i;
        acc += span;
    }
    return -1;
}

void DonutChart::mouseMoveEvent(QMouseEvent *event)
{
    const int idx = sliceAt(event->position());
    if (idx != m_hover) {
        m_hover = idx;
        update();
    }
    if (idx >= 0 && idx < m_slices.size()) {
        const PieSlice &s = m_slices.at(idx);
        const int pct = m_total > 0 ? qRound(100.0 * s.seconds / m_total) : 0;
        const QString tip = QStringLiteral("%1\n%2 · %3%")
                                .arg(s.name, Model::formatDurationCn(s.seconds))
                                .arg(pct);
        QToolTip::showText(event->globalPosition().toPoint(), tip, this);
    } else {
        QToolTip::hideText();
    }
    QWidget::mouseMoveEvent(event);
}

void DonutChart::leaveEvent(QEvent *event)
{
    m_hover = -1;
    update();
    QToolTip::hideText();
    QWidget::leaveEvent(event);
}

/* ========================================================================== */
/* BarChartWidget                                                             */
/* ========================================================================== */

BarChartWidget::BarChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

QSize BarChartWidget::sizeHint() const
{
    return QSize(360, 140);
}

void BarChartWidget::setData(const QVector<Bar> &bars, int highlightIndex, bool dense, const QString &emptyText)
{
    m_bars = bars;
    m_highlight = highlightIndex;
    m_dense = dense;
    m_emptyText = emptyText;
    update();
}

void BarChartWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const qreal left = 4.0;
    const qreal right = 4.0;
    const qreal top = 22.0;
    const qreal bottom = 26.0;
    const QRectF plot(left, top, qMax<qreal>(10.0, width() - left - right), qMax<qreal>(10.0, height() - top - bottom));

    p.setFont(Theme::font(11, 500));
    qreal maxValue = 0.0;
    for (const Bar &b : m_bars)
        maxValue = qMax(maxValue, b.value);

    if (m_bars.isEmpty() || maxValue <= 0.0) {
        p.setPen(QPen(QColor("#E9DED2"), 1.0));
        p.drawLine(QPointF(plot.left(), plot.bottom()), QPointF(plot.right(), plot.bottom()));
        p.setPen(QColor("#A09085"));
        p.setFont(Theme::font(12, 500));
        p.drawText(plot, Qt::AlignCenter, m_emptyText.isEmpty() ? QStringLiteral("暂无专注记录") : m_emptyText);
        return;
    }

    // 横向参考线
    for (int i = 1; i <= 4; ++i) {
        const qreal y = plot.bottom() - plot.height() * (i / 4.0);
        p.setPen(QPen(QColor(i == 4 ? "#E7DACE" : "#F1E8DE"), 1.0));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }

    const int n = m_bars.size();
    const qreal slot = plot.width() / qreal(n);
    const qreal barWidth = m_dense ? qMax<qreal>(3.0, slot * 0.55) : qMin<qreal>(36.0, slot * 0.46);
    const qreal radius = qMin<qreal>(5.0, barWidth / 2.0);

    for (int i = 0; i < n; ++i) {
        const Bar &b = m_bars.at(i);
        const qreal cx = plot.left() + slot * (i + 0.5);
        const qreal h = b.value > 0 ? qMax<qreal>(3.0, plot.height() * (b.value / maxValue)) : 0.0;
        const qreal x = cx - barWidth / 2.0;
        const qreal y = plot.bottom() - h;

        if (h > 0.0) {
            QPainterPath path;
            path.moveTo(x, plot.bottom());
            path.lineTo(x, y + radius);
            path.quadTo(x, y, x + radius, y);
            path.lineTo(x + barWidth - radius, y);
            path.quadTo(x + barWidth, y, x + barWidth, y + radius);
            path.lineTo(x + barWidth, plot.bottom());
            path.closeSubpath();

            QLinearGradient grad(x, y, x, plot.bottom());
            const bool hl = (i == m_highlight);
            grad.setColorAt(0.0, hl ? QColor("#F58A72") : QColor("#EE7B65"));
            grad.setColorAt(1.0, hl ? QColor("#E55743") : QColor("#E96A55"));
            p.setPen(Qt::NoPen);
            p.setBrush(grad);
            p.drawPath(path);

            if (!m_dense) {
                p.setFont(Theme::font(11, 600));
                p.setPen(QColor("#79685D"));
                QString label;
                if (b.value >= 36000.0)
                    label = QStringLiteral("%1h").arg(b.value / 3600.0, 0, 'f', 1);
                else {
                    const int mins = qRound(b.value / 60.0);
                    label = mins > 0 ? QString::number(mins) : QStringLiteral("<1");
                }
                p.drawText(QRectF(cx - slot / 2.0, y - 19.0, slot, 16.0), Qt::AlignHCenter | Qt::AlignBottom, label);
            }
        }

        if (b.showLabel) {
            p.setFont(Theme::font(11, i == m_highlight ? 700 : 500));
            p.setPen(i == m_highlight ? QColor("#D24A35") : QColor("#9C8C81"));
            p.drawText(QRectF(cx - slot / 2.0, plot.bottom() + 6.0, slot, 16.0), Qt::AlignHCenter | Qt::AlignTop, b.label);
        }
    }
}

/* ========================================================================== */
/* GuideOverlay                                                               */
/* ========================================================================== */

GuideOverlay::GuideOverlay(QWidget *parent, QWidget *target)
    : QWidget(parent)
    , m_target(target)
{
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMouseTracking(true);
    if (parent)
        setGeometry(parent->rect());
}

void GuideOverlay::refreshLayout()
{
    QWidget *par = parentWidget();
    if (!par || !m_target)
        return;
    setGeometry(par->rect());

    const QRect tr(m_target->mapTo(par, QPoint(0, 0)), m_target->size());
    const int bw = 300;
    const int bh = 104;
    const int margin = 14;
    const int bx = qMax(margin, width() - bw - margin);
    const int by = qBound(margin, tr.bottom() + 102, qMax(margin, height() - bh - margin));
    m_bubbleRect = QRect(bx, by, bw, bh);
    m_closeRect = QRect(m_bubbleRect.right() - 35, m_bubbleRect.top() + 8, 27, 27);

    const QPointF start(m_bubbleRect.left(), m_bubbleRect.top() + 34.0);
    const QPointF end(tr.right() - 2.0, tr.center().y() + 2.0);
    const qreal gap = qMax<qreal>(20.0, start.x() - end.x());
    const QPointF c1(start.x() - qMin<qreal>(58.0, gap * 0.46), start.y());
    const QPointF c2(end.x() + qMin<qreal>(44.0, gap * 0.38), end.y() - 6.0);

    m_arrow = QPainterPath();
    m_arrow.moveTo(start);
    m_arrow.cubicTo(c1, c2, end);

    const QPointF d = end - c2;
    const qreal len = qMax<qreal>(0.001, std::hypot(d.x(), d.y()));
    const QPointF u(d.x() / len, d.y() / len);
    const QPointF nrm(-u.y(), u.x());
    const QPointF tip = end + u * 2.0;
    const QPointF base = tip - u * 11.0;
    m_head.clear();
    m_head << tip << (base + nrm * 5.0) << (base - nrm * 5.0);

    QRegion region(m_bubbleRect.adjusted(-2, -2, 2, 2));
    QRect arrowBox = m_arrow.boundingRect().toAlignedRect().united(m_head.boundingRect().toAlignedRect());
    region += QRegion(arrowBox.adjusted(-10, -10, 10, 10));
    setMask(region);
    raise();
    update();
}

void GuideOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    if (m_bubbleRect.isNull())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // 箭头浅色描边，保证压在卡片上仍清晰
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 252, 248, 235), 7.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(m_arrow);
    p.setPen(QPen(QColor(255, 252, 248, 235), 4.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(QColor(255, 252, 248, 235));
    p.drawPolygon(m_head);

    // 虚线箭头
    QPen dash(QColor("#2B2323"), 2.3, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    dash.setDashPattern({5.0, 4.5});
    p.setPen(dash);
    p.setBrush(Qt::NoBrush);
    p.drawPath(m_arrow);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#2B2323"));
    p.drawPolygon(m_head);

    // 气泡阴影
    const QRectF br(m_bubbleRect);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(60, 34, 22, 34));
    p.drawRoundedRect(br.translated(0, 4), 16, 16);

    // 气泡主体
    p.setBrush(QColor("#2B2323"));
    p.setPen(QPen(QColor(255, 255, 255, 24), 1.0));
    p.drawRoundedRect(br, 16, 16);

    p.setFont(Theme::font(14, 700));
    p.setPen(QColor("#FFF9F3"));
    p.drawText(QRect(m_bubbleRect.left() + 20, m_bubbleRect.top() + 13, m_bubbleRect.width() - 62, 24),
               Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("给这次专注起个名字"));

    p.setFont(Theme::font(12, 500));
    p.setPen(QColor("#E8DCD3"));
    p.drawText(QRect(m_bubbleRect.left() + 20, m_bubbleRect.top() + 42, m_bubbleRect.width() - 34, 20),
               Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("比如「学数学」「学英语」，也可以自己写"));
    p.drawText(QRect(m_bubbleRect.left() + 20, m_bubbleRect.top() + 65, m_bubbleRect.width() - 34, 20),
               Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("统计饼图会用不同颜色区分每种用途"));

    // 关闭按钮
    const QPointF cc = QRectF(m_closeRect).center();
    p.setPen(Qt::NoPen);
    p.setBrush(m_closeHover ? QColor(255, 255, 255, 46) : QColor(255, 255, 255, 26));
    p.drawEllipse(cc, 11.5, 11.5);
    QPen xPen(QColor("#FFF6EF"), 1.8, Qt::SolidLine, Qt::RoundCap);
    p.setPen(xPen);
    p.drawLine(cc + QPointF(-4, -4), cc + QPointF(4, 4));
    p.drawLine(cc + QPointF(-4, 4), cc + QPointF(4, -4));
}

void GuideOverlay::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_closeRect.adjusted(-6, -6, 6, 6).contains(event->pos())) {
        hide();
        emit dismissed();
        event->accept();
        return;
    }
    event->accept();
}

void GuideOverlay::mouseMoveEvent(QMouseEvent *event)
{
    const bool hover = m_closeRect.adjusted(-6, -6, 6, 6).contains(event->pos());
    if (hover != m_closeHover) {
        m_closeHover = hover;
        setCursor(hover ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

/* ========================================================================== */
/* WarningPopup                                                               */
/* ========================================================================== */

WarningPopup::WarningPopup(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFixedSize(424, 260);
    setStyleSheet(QStringLiteral("QFrame#popupCard { background: #FFFCF8; border: 1.5px solid #E55743; border-radius: 18px; }"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 14, 14, 14);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("popupCard"));
    auto *shadow = new QGraphicsDropShadowEffect(m_card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(80, 30, 18, 96));
    m_card->setGraphicsEffect(shadow);
    outer->addWidget(m_card);

    auto *lay = new QVBoxLayout(m_card);
    lay->setContentsMargins(20, 12, 20, 12);
    lay->setSpacing(6);

    // 第一行：标识
    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(7);
    auto *badge = new QLabel(QStringLiteral("!"), m_card);
    badge->setFixedSize(21, 21);
    badge->setAlignment(Qt::AlignCenter);
    badge->setStyleSheet(QStringLiteral("background:#FCE3DE; color:#C73A29; border-radius:10px; font-size:13px; font-weight:800;"));
    auto *popTitle = new QLabel(QStringLiteral("专注守护 · 分心提醒"), m_card);
    popTitle->setStyleSheet(QStringLiteral("font-size:12px; font-weight:700; color:#B63B2A;"));
    m_mode = new QLabel(QStringLiteral("累计分心倒计时"), m_card);
    m_mode->setStyleSheet(QStringLiteral("font-size:11px; color:#A5786D;"));
    topRow->addWidget(badge);
    topRow->addWidget(popTitle);
    topRow->addStretch(1);
    topRow->addWidget(m_mode);
    lay->addLayout(topRow);

    // 第二行：标题 + 红色倒计时
    auto *mainRow = new QHBoxLayout;
    mainRow->setContentsMargins(0, 0, 0, 0);
    mainRow->setSpacing(10);

    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(3);
    m_headline = new ElidedLabel(m_card);
    m_headline->setStyleSheet(QStringLiteral("font-size:14px; font-weight:700; color:#2B2323;"));
    m_headline->setMinimumHeight(22);
    m_detected = new ElidedLabel(m_card);
    m_detected->setStyleSheet(QStringLiteral("font-size:12px; color:#8F7F74;"));
    m_detected->setMinimumHeight(18);
    left->addWidget(m_headline);
    left->addWidget(m_detected);
    left->addStretch(1);

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    m_countdown = new QLabel(QStringLiteral("05:00"), m_card);
    m_countdown->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_countdown->setStyleSheet(QStringLiteral("font-family:'Segoe UI'; font-size:31px; font-weight:800; color:#D93A2B;"));
    m_countdown->setFixedWidth(128);
    m_countUnit = new QLabel(QStringLiteral("后关闭干扰页面"), m_card);
    m_countUnit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_countUnit->setStyleSheet(QStringLiteral("font-size:11px; font-weight:600; color:#B94B3A;"));
    right->addWidget(m_countdown);
    right->addWidget(m_countUnit);

    mainRow->addLayout(left, 1);
    mainRow->addLayout(right, 0);
    lay->addLayout(mainRow);

    // 第三行：激励话术
    m_encourage = new QLabel(m_card);
    m_encourage->setWordWrap(true);
    m_encourage->setFixedHeight(40);
    m_encourage->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_encourage->setStyleSheet(QStringLiteral("font-size:12px; color:#6B5A50;"));
    lay->addWidget(m_encourage);

    // 第四行：提示 + 纠错按钮
    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(8);
    m_hint = new QLabel(QStringLiteral("关掉它，主倒计时会自动恢复"), m_card);
    m_hint->setStyleSheet(QStringLiteral("font-size:11px; color:#9A8A7F;"));
    m_trustBtn = new QPushButton(QStringLiteral("这是学习内容"), m_card);
    m_trustBtn->setObjectName(QStringLiteral("miniBtn"));
    m_trustBtn->setFixedHeight(28);
    m_trustBtn->setCursor(Qt::PointingHandCursor);
    m_trustBtn->setToolTip(QStringLiteral("判定有误时点击：本轮专注内信任当前页面"));
    bottomRow->addWidget(m_hint);
    bottomRow->addStretch(1);
    bottomRow->addWidget(m_trustBtn);
    lay->addLayout(bottomRow);

    connect(m_trustBtn, &QPushButton::clicked, this, &WarningPopup::trustRequested);
}

void WarningPopup::placeAtBottomRight()
{
    QScreen *scr = QGuiApplication::screenAt(QCursor::pos());
    if (!scr)
        scr = QGuiApplication::primaryScreen();
    if (!scr)
        return;
    const QRect avail = scr->availableGeometry();
    move(avail.right() - width() + 1 - 4, avail.bottom() - height() + 1 - 4);
}

void WarningPopup::showFor(const QString &taskName, const QString &detected, qint64 remainingMs, int variant)
{
    const QString shortName = Model::shortTaskName(taskName, 8);
    m_headline->setFullText(QStringLiteral("当前内容与「%1」无关").arg(shortName));
    m_detected->setFullText(detected.trimmed().isEmpty() ? QStringLiteral("当前前台内容") : detected.trimmed());

    const QString lines[] = {
        QStringLiteral("关掉它，把注意力带回「%1」。真正的进步，发生在你愿意拉回注意力的这一刻。"),
        QStringLiteral("别让短暂的放松偷走节奏。回到「%1」，你依然在正确的轨道上。"),
        QStringLiteral("再坚持一下，把这段时间留给「%1」。关掉它，未来的你会感谢现在的自己。"),
        QStringLiteral("专注不是硬撑，而是每次都把注意力带回来。关掉它，继续「%1」。"),
    };
    m_encourage->setText(lines[qAbs(variant) % 4].arg(shortName));
    m_mode->setText(QStringLiteral("累计分心倒计时"));
    m_countUnit->setText(QStringLiteral("后关闭干扰页面"));
    m_hint->setText(QStringLiteral("关掉它，主倒计时会自动恢复"));
    m_trustBtn->setVisible(true);
    m_trustBtn->setEnabled(true);
    setRemaining(remainingMs);
    placeAtBottomRight();
    show();
    raise();
}

void WarningPopup::setRemaining(qint64 remainingMs)
{
    m_countdown->setText(Model::formatClock(remainingMs));
}

void WarningPopup::setEnforcing()
{
    m_headline->setFullText(QStringLiteral("正在关闭干扰页面…"));
    m_mode->setText(QStringLiteral("正在执行"));
    m_countdown->setText(QStringLiteral("00:00"));
    m_countUnit->setText(QStringLiteral("正在处理…"));
    m_encourage->setText(QStringLiteral("分心额度已用完，正在帮你关闭当前干扰内容。"));
    m_hint->setText(QStringLiteral("关闭后自动回到专注倒计时"));
    m_trustBtn->setEnabled(false);
    m_trustBtn->setVisible(false);
}

/* ========================================================================== */
/* AskPopup                                                                   */
/* ========================================================================== */

AskPopup::AskPopup(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFixedSize(460, 268);
    setStyleSheet(QStringLiteral("QFrame#askCard { background: #FFFCF8; border: 1.5px solid #D9A441; border-radius: 18px; }"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 14, 14, 14);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("askCard"));
    auto *shadow = new QGraphicsDropShadowEffect(m_card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(60, 40, 15, 90));
    m_card->setGraphicsEffect(shadow);
    outer->addWidget(m_card);

    auto *lay = new QVBoxLayout(m_card);
    lay->setContentsMargins(20, 12, 20, 12);
    lay->setSpacing(5);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(7);
    m_badge = new QLabel(QStringLiteral("?"), m_card);
    m_badge->setFixedSize(21, 21);
    m_badge->setAlignment(Qt::AlignCenter);
    m_badge->setStyleSheet(QStringLiteral("background:#FBF0D8; color:#9A6A14; border-radius:10px; font-size:13px; font-weight:800;"));
    m_popupTitle = new QLabel(QStringLiteral("专注守护 · 需要你确认"), m_card);
    m_popupTitle->setStyleSheet(QStringLiteral("font-size:12px; font-weight:700; color:#8A5E16;"));
    m_mode = new QLabel(QStringLiteral("待确认 · 10s"), m_card);
    m_mode->setStyleSheet(QStringLiteral("font-size:11px; color:#B08A4A;"));
    topRow->addWidget(m_badge);
    topRow->addWidget(m_popupTitle);
    topRow->addStretch(1);
    topRow->addWidget(m_mode);
    lay->addLayout(topRow);

    m_headline = new ElidedLabel(m_card);
    m_headline->setStyleSheet(QStringLiteral("font-size:15px; font-weight:700; color:#2B2323;"));
    m_headline->setFixedHeight(23);
    lay->addWidget(m_headline);

    m_detected = new ElidedLabel(m_card);
    m_detected->setStyleSheet(QStringLiteral("font-size:12px; color:#8F7F74;"));
    m_detected->setFixedHeight(18);
    lay->addWidget(m_detected);

    m_body = new QLabel(m_card);
    m_body->setWordWrap(true);
    m_body->setFixedHeight(42);
    m_body->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_body->setStyleSheet(QStringLiteral("font-size:12px; color:#6B5A50;"));
    lay->addWidget(m_body);

    m_hint = new QLabel(m_card);
    m_hint->setWordWrap(true);
    m_hint->setFixedHeight(32);
    m_hint->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_hint->setStyleSheet(QStringLiteral("font-size:11px; color:#9A8A7F;"));
    lay->addWidget(m_hint);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(8);
    m_secondaryBtn = new QPushButton(m_card);
    m_secondaryBtn->setObjectName(QStringLiteral("askGhostBtn"));
    m_secondaryBtn->setFixedHeight(32);
    m_secondaryBtn->setCursor(Qt::PointingHandCursor);
    m_primaryBtn = new QPushButton(m_card);
    m_primaryBtn->setObjectName(QStringLiteral("askPrimaryBtn"));
    m_primaryBtn->setFixedHeight(32);
    m_primaryBtn->setCursor(Qt::PointingHandCursor);
    bottomRow->addStretch(1);
    bottomRow->addWidget(m_secondaryBtn);
    bottomRow->addWidget(m_primaryBtn);
    lay->addLayout(bottomRow);

    connect(m_primaryBtn, &QPushButton::clicked, this, &AskPopup::primaryRequested);
    connect(m_secondaryBtn, &QPushButton::clicked, this, &AskPopup::secondaryRequested);
}

void AskPopup::placeAtBottomRight()
{
    QScreen *scr = QGuiApplication::screenAt(QCursor::pos());
    if (!scr)
        scr = QGuiApplication::primaryScreen();
    if (!scr)
        return;
    const QRect avail = scr->availableGeometry();
    move(avail.right() - width() + 1 - 4, avail.bottom() - height() + 1 - 4);
}

void AskPopup::refreshModeText()
{
    m_mode->setText(QStringLiteral("%1 · %2s").arg(m_modeBase).arg(qMax(0, m_countdownSec)));
}

void AskPopup::setCountdown(int secondsLeft)
{
    m_countdownSec = qMax(0, secondsLeft);
    refreshModeText();
}

void AskPopup::showAmbiguous(const QString &taskName, const QString &detected)
{
    const QString shortName = Model::shortTaskName(taskName, 8);
    m_badge->setText(QStringLiteral("?"));
    m_popupTitle->setText(QStringLiteral("专注守护 · 需要你确认"));
    m_modeBase = QStringLiteral("待确认");
    m_headline->setFullText(QStringLiteral("这个页面和「%1」有关吗？").arg(shortName));
    m_detected->setFullText(detected.trimmed().isEmpty() ? QStringLiteral("当前前台页面") : detected.trimmed());
    m_body->setText(QStringLiteral("它看起来像游戏/下载类资源，但不在内置名单里。确认后本轮不再重复询问。"));
    m_hint->setText(QStringLiteral("停留超过 %1 秒未选择将按「无关」开始分心警告；离开此页会自动取消。").arg(10));
    m_primaryBtn->setText(QStringLiteral("是，学习内容"));
    m_secondaryBtn->setText(QStringLiteral("无关，开始警告"));
    m_primaryBtn->setMinimumWidth(116);
    m_secondaryBtn->setMinimumWidth(116);
    m_countdownSec = 10;
    refreshModeText();
    placeAtBottomRight();
    show();
    raise();
}

void AskPopup::showSwitch(const QString &currentTask, const QString &suggestedTask,
                          const QString &suggestedLabel, const QString &detected)
{
    const QString currentShort = Model::shortTaskName(currentTask, 7);
    const QString suggestedShort = Model::shortTaskName(suggestedTask, 7);
    const QString label = suggestedLabel.trimmed().isEmpty() ? QStringLiteral("其他学科") : suggestedLabel.trimmed();
    m_badge->setText(QStringLiteral("换"));
    m_popupTitle->setText(QStringLiteral("专注守护 · 切换用途"));
    m_modeBase = QStringLiteral("待选择");
    m_headline->setFullText(QStringLiteral("要切换本轮用途为「%1」吗？").arg(suggestedShort));
    m_detected->setFullText(detected.trimmed().isEmpty() ? QStringLiteral("当前前台页面") : detected.trimmed());
    m_body->setText(QStringLiteral("检测到「%1」相关内容，当前用途是「%2」。切换后倒计时连续保留，分心额度重新计算。")
                        .arg(label, currentShort));
    m_hint->setText(QStringLiteral("只是看一眼，切回原页面会自动取消；超过 %1 秒未选择将按分心处理。").arg(12));
    m_primaryBtn->setText(QStringLiteral("切换为 %1").arg(suggestedShort));
    m_secondaryBtn->setText(QStringLiteral("暂不，继续当前用途"));
    m_primaryBtn->setMinimumWidth(124);
    m_secondaryBtn->setMinimumWidth(140);
    m_countdownSec = 12;
    refreshModeText();
    placeAtBottomRight();
    show();
    raise();
}
/* ========================================================================== */
/* ToastPopup                                                                 */
/* ========================================================================== */

ToastPopup::ToastPopup(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFixedWidth(440);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 14, 14, 14);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("toastCard"));
    auto *shadow = new QGraphicsDropShadowEffect(m_card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(60, 34, 22, 84));
    m_card->setGraphicsEffect(shadow);
    outer->addWidget(m_card);

    auto *lay = new QVBoxLayout(m_card);
    lay->setContentsMargins(20, 13, 20, 15);
    lay->setSpacing(6);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(7);
    m_badge = new QLabel(m_card);
    m_badge->setFixedSize(24, 24);
    m_badge->setAlignment(Qt::AlignCenter);
    m_eyebrow = new QLabel(m_card);
    m_eyebrow->setStyleSheet(QStringLiteral("font-size:12px; font-weight:700; color:#C43F2B;"));
    m_closeBtn = new QPushButton(QStringLiteral("×"), m_card);
    m_closeBtn->setObjectName(QStringLiteral("toastClose"));
    m_closeBtn->setFixedSize(24, 24);
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    m_closeBtn->setToolTip(QStringLiteral("关闭提示"));
    topRow->addWidget(m_badge);
    topRow->addWidget(m_eyebrow);
    topRow->addStretch(1);
    topRow->addWidget(m_closeBtn);
    lay->addLayout(topRow);

    m_headline = new QLabel(m_card);
    m_headline->setWordWrap(true);
    m_headline->setFixedWidth(366);
    m_headline->setStyleSheet(QStringLiteral("font-size:16px; font-weight:700; color:#2B2323;"));
    lay->addWidget(m_headline);

    m_body = new QLabel(m_card);
    m_body->setWordWrap(true);
    m_body->setFixedWidth(366);
    m_body->setTextFormat(Qt::PlainText);
    m_body->setStyleSheet(QStringLiteral("font-size:12px; color:#6B5A50;"));
    lay->addWidget(m_body);

    m_hideTimer = new QTimer(this);
    m_hideTimer->setInterval(100);
    m_hideTimer->setTimerType(Qt::CoarseTimer);
    connect(m_hideTimer, &QTimer::timeout, this, [this]() {
        if (m_hovered)
            return;
        m_leftMs -= 100;
        if (m_leftMs <= 0)
            dismiss();
    });
    connect(m_closeBtn, &QPushButton::clicked, this, &ToastPopup::dismiss);
}

void ToastPopup::showToast(const QString &eyebrow, const QString &headline, const QString &body,
                           const QString &accentHex, const QString &badgeText, int durationMs)
{
    const QColor accent(accentHex);
    const QString accentName = accent.name();
    m_card->setStyleSheet(QStringLiteral("QFrame#toastCard { background: #FFFCF8; border: 1.5px solid %1; border-radius: 18px; }").arg(accentName));
    m_badge->setText(badgeText);
    m_badge->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,0.14); color: %4; border-radius: 12px; font-size: 12px; font-weight: 800;")
                               .arg(accent.red()).arg(accent.green()).arg(accent.blue()).arg(accentName));
    m_eyebrow->setText(eyebrow);
    m_eyebrow->setStyleSheet(QStringLiteral("font-size:12px; font-weight:700; color:%1;").arg(accentName));
    m_headline->setText(headline);
    m_body->setText(body);

    m_leftMs = qMax(1500, durationMs);
    m_hovered = false;
    layout()->activate();
    adjustSize();
    placeAtBottomRight();
    show();
    raise();
    m_hideTimer->start();
}

QString ToastPopup::headline() const
{
    return m_headline ? m_headline->text() : QString();
}

void ToastPopup::dismiss()
{
    m_hideTimer->stop();
    if (!isVisible())
        return;
    hide();
    emit dismissed();
}

void ToastPopup::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    QWidget::enterEvent(event);
}

void ToastPopup::leaveEvent(QEvent *event)
{
    m_hovered = false;
    QWidget::leaveEvent(event);
}

void ToastPopup::placeAtBottomRight()
{
    QScreen *scr = QGuiApplication::screenAt(QCursor::pos());
    if (!scr)
        scr = QGuiApplication::primaryScreen();
    if (!scr)
        return;
    const QRect avail = scr->availableGeometry();
    move(avail.right() - width() + 1 - 4, avail.bottom() - height() + 1 - 4);
}
