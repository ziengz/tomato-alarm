#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QLabel>
#include <QPainterPath>
#include <QPolygonF>
#include <QRect>
#include <QVector>
#include <QWidget>

class QFrame;
class QGraphicsDropShadowEffect;
class QLabel;
class QPainter;
class QPropertyAnimation;
class QPushButton;
class QSpinBox;
class QTimer;

class ElidedLabel : public QLabel {
public:
    explicit ElidedLabel(QWidget *parent = nullptr);
    void setFullText(const QString &text);
    QString fullText() const { return m_fullText; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_fullText;
};

class ToggleSwitch : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal knob READ knob WRITE setKnob)
public:
    explicit ToggleSwitch(QWidget *parent = nullptr);
    QSize sizeHint() const override;
    qreal knob() const { return m_knob; }
    void setKnob(qreal value);
    void setCheckedInstant(bool on);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    qreal m_knob = 0.0;
    QPropertyAnimation *m_anim = nullptr;
};

class NumberStepper : public QWidget {
    Q_OBJECT
public:
    explicit NumberStepper(QWidget *parent = nullptr);
    void setRange(int minimum, int maximum);
    void setSingleStep(int step);
    void setSuffix(const QString &suffix);
    int value() const;
    void setValue(int value);

signals:
    void valueChanged(int value);

private:
    QSpinBox *m_spin = nullptr;
    QPushButton *m_minus = nullptr;
    QPushButton *m_plus = nullptr;
};

enum class RingPhase {
    Idle,
    Running,
    Paused,
    Warning
};

class TimerRing : public QWidget {
    Q_OBJECT
public:
    explicit TimerRing(QWidget *parent = nullptr);
    void setData(qint64 remainingMs, qint64 totalMs, const QString &taskName, RingPhase phase, bool guardOn);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    qint64 m_remainingMs = 25 * 60 * 1000;
    qint64 m_totalMs = 25 * 60 * 1000;
    QString m_taskName = QStringLiteral("学习");
    RingPhase m_phase = RingPhase::Idle;
    bool m_guardOn = true;
};

struct PieSlice {
    QString name;
    QColor color;
    int seconds = 0;
};

class DonutChart : public QWidget {
    Q_OBJECT
public:
    explicit DonutChart(QWidget *parent = nullptr);
    void setSlices(const QVector<PieSlice> &slices);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    int sliceAt(const QPointF &pos) const;
    QVector<PieSlice> m_slices;
    int m_total = 0;
    int m_hover = -1;
};

class BarChartWidget : public QWidget {
    Q_OBJECT
public:
    struct Bar {
        QString label;
        double value = 0.0;
        bool showLabel = true;
    };

    explicit BarChartWidget(QWidget *parent = nullptr);
    void setData(const QVector<Bar> &bars, int highlightIndex, bool dense, const QString &emptyText);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<Bar> m_bars;
    int m_highlight = -1;
    bool m_dense = false;
    QString m_emptyText;
};

class GuideOverlay : public QWidget {
    Q_OBJECT
public:
    explicit GuideOverlay(QWidget *parent, QWidget *target);
    void refreshLayout();

signals:
    void dismissed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    QWidget *m_target = nullptr;
    QRect m_bubbleRect;
    QRect m_closeRect;
    QPainterPath m_arrow;
    QPolygonF m_head;
    bool m_closeHover = false;
};

class WarningPopup : public QWidget {
    Q_OBJECT
public:
    explicit WarningPopup(QWidget *parent = nullptr);
    void showFor(const QString &taskName, const QString &detected, qint64 remainingMs, int variant);
    void setRemaining(qint64 remainingMs);
    void setEnforcing();

signals:
    void trustRequested();

private:
    void placeAtBottomRight();

    QFrame *m_card = nullptr;
    QLabel *m_mode = nullptr;
    ElidedLabel *m_headline = nullptr;
    ElidedLabel *m_detected = nullptr;
    QLabel *m_countdown = nullptr;
    QLabel *m_countUnit = nullptr;
    QLabel *m_encourage = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_trustBtn = nullptr;
};

// 待确认/建议切换用途的右下角询问弹窗。两按钮交互：primary=确认相关/切换用途，
// secondary=确认无关/暂不切换。不抢焦点，离开当前页面时由主窗口自动隐藏。
class AskPopup : public QWidget {
    Q_OBJECT
public:
    explicit AskPopup(QWidget *parent = nullptr);
    void showAmbiguous(const QString &taskName, const QString &detected);
    void showSwitch(const QString &currentTask, const QString &suggestedTask,
                    const QString &suggestedLabel, const QString &detected);
    void setCountdown(int secondsLeft);

signals:
    void primaryRequested();
    void secondaryRequested();

private:
    void placeAtBottomRight();
    void refreshModeText();

    QFrame *m_card = nullptr;
    QLabel *m_badge = nullptr;
    QLabel *m_popupTitle = nullptr;
    QLabel *m_mode = nullptr;
    ElidedLabel *m_headline = nullptr;
    ElidedLabel *m_detected = nullptr;
    QLabel *m_body = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_primaryBtn = nullptr;
    QPushButton *m_secondaryBtn = nullptr;
    QString m_modeBase;
    int m_countdownSec = 0;
};

// 右下角轻提示卡：番茄完成 / 静止画面提醒。不抢焦点、自动消失、鼠标悬停时暂停倒计时，
// 也可点右上角 × 立即关闭。
class ToastPopup : public QWidget {
    Q_OBJECT
public:
    explicit ToastPopup(QWidget *parent = nullptr);
    void showToast(const QString &eyebrow, const QString &headline, const QString &body,
                   const QString &accentHex, const QString &badgeText, int durationMs = 6500);
    QString headline() const;
    void dismiss();

signals:
    void dismissed();

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void placeAtBottomRight();

    QFrame *m_card = nullptr;
    QLabel *m_badge = nullptr;
    QLabel *m_eyebrow = nullptr;
    QLabel *m_headline = nullptr;
    QLabel *m_body = nullptr;
    QPushButton *m_closeBtn = nullptr;
    QTimer *m_hideTimer = nullptr;
    int m_leftMs = 0;
    bool m_hovered = false;
};