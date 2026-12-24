#include "theme.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QStyleFactory>
#include <QtMath>

namespace Theme {

QColor tomato() { return QColor(QStringLiteral("#E55743")); }
QColor tomatoDark() { return QColor(QStringLiteral("#C9412D")); }
QColor cream() { return QColor(QStringLiteral("#F6F0E7")); }
QColor ink() { return QColor(QStringLiteral("#2B2323")); }
QColor muted() { return QColor(QStringLiteral("#8F7F74")); }
QColor leaf() { return QColor(QStringLiteral("#4E9A62")); }

QFont font(int pixelSize, int weight)
{
    QFont f(QStringLiteral("Microsoft YaHei UI"));
    f.setStyleHint(QFont::SansSerif);
    f.setPixelSize(pixelSize);
    f.setWeight(static_cast<QFont::Weight>(qBound(100, weight, 900)));
    return f;
}

static void paintTomato(QPainter &p)
{
    p.setRenderHint(QPainter::Antialiasing, true);

    // 柔和投影
    QRadialGradient shadow(QPointF(128, 142), 112);
    shadow.setColorAt(0.72, QColor(120, 34, 20, 24));
    shadow.setColorAt(1.0, QColor(120, 34, 20, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(shadow);
    p.drawEllipse(QPointF(128, 146), 110, 104);

    // 番茄果体
    QPainterPath body;
    body.moveTo(128, 62);
    body.cubicTo(190, 54, 236, 94, 232, 148);
    body.cubicTo(228, 202, 182, 232, 128, 232);
    body.cubicTo(74, 232, 28, 202, 24, 148);
    body.cubicTo(20, 94, 66, 54, 128, 62);
    body.closeSubpath();

    QRadialGradient grad(QPointF(98, 108), 150);
    grad.setColorAt(0.0, QColor("#FF9A7C"));
    grad.setColorAt(0.42, QColor("#EF654C"));
    grad.setColorAt(0.82, QColor("#D94632"));
    grad.setColorAt(1.0, QColor("#BE3324"));
    p.setBrush(grad);
    p.drawPath(body);

    // 左上柔光
    p.save();
    p.translate(88, 102);
    p.rotate(-28);
    p.setBrush(QColor(255, 255, 255, 68));
    p.drawEllipse(QPointF(0, 0), 34, 17);
    p.restore();

    // 顶部叶冠
    QPainterPath leafPath;
    leafPath.moveTo(128, 66);
    leafPath.cubicTo(116, 50, 92, 42, 78, 48);
    leafPath.cubicTo(96, 58, 108, 68, 122, 76);
    leafPath.closeSubpath();

    QPainterPath leaf2;
    leaf2.moveTo(128, 66);
    leaf2.cubicTo(140, 50, 164, 42, 178, 48);
    leaf2.cubicTo(160, 58, 148, 68, 134, 76);
    leaf2.closeSubpath();

    QPainterPath leafCenter;
    leafCenter.moveTo(128, 72);
    leafCenter.cubicTo(122, 52, 128, 36, 142, 22);
    leafCenter.cubicTo(146, 42, 142, 60, 132, 76);
    leafCenter.closeSubpath();

    QLinearGradient leafGrad(QPointF(128, 26), QPointF(128, 78));
    leafGrad.setColorAt(0.0, QColor("#76BD7C"));
    leafGrad.setColorAt(1.0, QColor("#3C8655"));
    p.setBrush(leafGrad);
    p.drawPath(leafPath);
    p.drawPath(leaf2);
    p.drawPath(leafCenter);

    p.setPen(QPen(QColor("#2F7046"), 7, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(128, 68), QPointF(128, 46));
}

QPixmap appPixmap(int size)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.scale(size / 256.0, size / 256.0);
    paintTomato(p);
    return pm;
}

QIcon appIcon()
{
    QIcon icon;
    for (int sz : {16, 20, 24, 32, 40, 48, 64, 128, 256})
        icon.addPixmap(appPixmap(sz));
    return icon;
}

static void paintNavGlyph(QPainter &p, const QString &kind, const QColor &color)
{
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    if (kind == QStringLiteral("timer")) {
        p.drawEllipse(QPointF(10, 11.2), 6.7, 6.7);
        p.drawLine(QPointF(10, 11.2), QPointF(10, 7.4));
        p.drawLine(QPointF(10, 11.2), QPointF(12.9, 12.6));
        p.drawLine(QPointF(8.0, 2.1), QPointF(12.0, 2.1));
        p.drawLine(QPointF(10, 2.1), QPointF(10, 4.4));
    } else if (kind == QStringLiteral("stats")) {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2.8, 10.4, 3.3, 6.8), 1.4, 1.4);
        p.drawRoundedRect(QRectF(8.35, 6.3, 3.3, 10.9), 1.4, 1.4);
        p.drawRoundedRect(QRectF(13.9, 2.8, 3.3, 14.4), 1.4, 1.4);
    } else {
        const qreal ys[] = {5.0, 10.0, 15.0};
        const qreal xs[] = {13.1, 6.9, 12.0};
        for (int i = 0; i < 3; ++i) {
            p.drawLine(QPointF(2.8, ys[i]), QPointF(17.2, ys[i]));
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(xs[i], ys[i]), 2.25, 2.25);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
        }
    }
}

QIcon navIcon(const QString &kind, const QColor &offColor, const QColor &onColor)
{
    QIcon icon;
    auto build = [&](const QColor &c) {
        QPixmap pm(40, 40);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.scale(2.0, 2.0);
        paintNavGlyph(p, kind, c);
        return pm;
    };
    const QPixmap off = build(offColor);
    const QPixmap on = build(onColor);
    icon.addPixmap(off, QIcon::Normal, QIcon::Off);
    icon.addPixmap(off, QIcon::Active, QIcon::Off);
    icon.addPixmap(on, QIcon::Normal, QIcon::On);
    icon.addPixmap(on, QIcon::Active, QIcon::On);
    icon.addPixmap(on, QIcon::Selected, QIcon::On);
    return icon;
}

QPixmap dotPixmap(const QString &colorHex, int logicalSize)
{
    const int px = logicalSize * 2;
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(2.0, 2.0);
    const QColor c(colorHex);
    QColor halo = c;
    halo.setAlpha(46);
    p.setPen(Qt::NoPen);
    p.setBrush(halo);
    p.drawEllipse(QPointF(logicalSize / 2.0, logicalSize / 2.0), logicalSize * 0.5, logicalSize * 0.5);
    p.setBrush(c);
    p.drawEllipse(QPointF(logicalSize / 2.0, logicalSize / 2.0), logicalSize * 0.30, logicalSize * 0.30);
    return pm;
}

QString styleSheet()
{
    return QStringLiteral(R"QSS(
* { outline: none; }
QWidget { color: #2B2323; font-family: "Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI"; font-size: 13px; }
QMainWindow, QWidget#appRoot { background: #F6F0E7; }
QLabel { background: transparent; }

/* ---------- 侧边栏 ---------- */
QFrame#sidebar { background: #241D1D; border: none; }
QLabel#brandTitle { color: #FFF9F3; font-size: 20px; font-weight: 700; }
QLabel#brandSub { color: #A49388; font-size: 10px; font-weight: 600; }
QLabel#sideCaption { color: #8E7E75; font-size: 11px; font-weight: 600; }
QPushButton#navButton {
    background: transparent; color: #D9CCC3; border: none; border-left: 3px solid transparent;
    text-align: left; padding: 0 14px 0 20px; font-size: 14px; font-weight: 600;
}
QPushButton#navButton:hover { background: #2D2423; color: #FFFFFF; }
QPushButton#navButton:checked { background: #382C2A; color: #FFFFFF; border-left: 3px solid #F06850; }
QFrame#sidebarCard { background: #2E2524; border: 1px solid #403331; border-radius: 16px; }
QLabel#sideCardCaption { color: #B5A59B; font-size: 11px; }
QLabel#sideCardValue { color: #FFF9F3; font-size: 18px; font-weight: 700; }
QLabel#sideCardFoot { color: #887970; font-size: 10px; }

/* ---------- 页头 ---------- */
QLabel#pageTitle { font-size: 25px; font-weight: 700; color: #2B2323; }
QLabel#pageSubtitle { font-size: 12px; color: #8F7F74; }

/* ---------- 卡片与通用文字 ---------- */
QFrame#card { background: #FFFCF8; border: 1px solid #EBE0D4; border-radius: 20px; }
QFrame#metricCard { background: #FFFCF8; border: 1px solid #EBE0D4; border-radius: 16px; }
QLabel#sectionTitle { font-size: 15px; font-weight: 700; color: #2B2323; }
QLabel#hint { font-size: 12px; color: #8F7F74; }
QLabel#tinyHint { font-size: 11px; color: #96867B; }
QLabel#metricValue { font-size: 22px; font-weight: 700; color: #2B2323; }
QLabel#metricCaption { font-size: 11px; color: #8F7F74; }
QLabel#rowTitle { font-size: 13px; font-weight: 600; color: #2F2724; }
QLabel#rowMeta { font-size: 11px; color: #938378; }
QLabel#footnote { font-size: 11px; color: #938378; }
QFrame#hline { background: #EFE5DA; border: none; min-height: 1px; max-height: 1px; }

/* ---------- 输入与按钮 ---------- */
QLineEdit#purposeEdit {
    background: #FAF5EE; border: 1.5px solid #E5D9CB; border-radius: 14px;
    padding: 0 12px 0 8px; font-size: 16px; font-weight: 600; color: #2B2323;
    selection-background-color: #F06850; selection-color: #FFFFFF;
}
QLineEdit#purposeEdit:hover { border-color: #DACABC; }
QLineEdit#purposeEdit:focus { background: #FFFFFF; border: 1.5px solid #E55743; }
QLineEdit#purposeEdit:disabled { background: #F4EEE6; color: #77695F; border-color: #E8DED2; }

QPushButton#chip {
    background: #F7F0E7; color: #6D5C51; border: 1px solid #EADFD2; border-radius: 14px;
    padding: 0 8px; font-size: 12px; font-weight: 500;
}
QPushButton#chip:hover { background: #F2E6D9; }
QPushButton#chip:checked { background: #FCE9E4; color: #C43F2B; border: 1px solid #F0B1A4; font-weight: 700; }
QPushButton#chip:disabled { color: #A99B90; background: #F7F2EC; border-color: #EEE5DB; }

QPushButton#durationChip {
    background: #FFFDF9; color: #65554B; border: 1px solid #E2D6C9; border-radius: 15px;
    padding: 0 10px; font-size: 12px; font-weight: 600;
}
QPushButton#durationChip:hover { background: #F7EFE6; }
QPushButton#durationChip:checked { background: #2B2323; color: #FFFFFF; border: 1px solid #2B2323; font-weight: 700; }
QPushButton#durationChip:disabled { color: #B5A89E; background: #F6F1EB; border-color: #EDE4DA; }
QPushButton#durationChip:checked:disabled { color: #FFFFFF; background: #75675F; border-color: #75675F; }

QPushButton#primaryBtn {
    background: #E55743; color: #FFFFFF; border: none; border-radius: 23px;
    padding: 0 24px; font-size: 15px; font-weight: 700;
}
QPushButton#primaryBtn:hover { background: #D94A36; }
QPushButton#primaryBtn:pressed { background: #C33E2C; }
QPushButton#primaryBtn:disabled { background: #E9C8BF; color: #FFF8F4; }

QPushButton#secondaryBtn {
    background: #FFFDF9; color: #4A3D37; border: 1px solid #DCCFC1; border-radius: 23px;
    padding: 0 18px; font-size: 14px; font-weight: 600;
}
QPushButton#secondaryBtn:hover { background: #F8F1E8; border-color: #CDBDAE; }
QPushButton#secondaryBtn:pressed { background: #F2E8DC; }
QPushButton#secondaryBtn:disabled { color: #B4A79D; background: #F8F3EC; border-color: #ECE3D9; }

QPushButton#iconBtn {
    background: #FFFDF9; color: #5C4E45; border: 1px solid #E3D7CA; border-radius: 12px;
    font-size: 16px; font-weight: 600; padding: 0;
}
QPushButton#iconBtn:hover { background: #F8F0E7; }
QPushButton#iconBtn:pressed { background: #F1E6DA; }
QPushButton#iconBtn:disabled { color: #C9BDB2; background: #FAF6F1; border-color: #EEE6DD; }

QPushButton#miniBtn {
    background: #FFFDF9; color: #6B5A50; border: 1px solid #E3D7CA; border-radius: 12px;
    padding: 0 14px; font-size: 12px; font-weight: 600;
}
QPushButton#miniBtn:hover { background: #F8F0E7; }
QPushButton#miniBtn:disabled { color: #C3B7AC; background: #FAF6F1; }

QPushButton#outlineBtn {
    background: #FFFDF9; color: #4A3D37; border: 1px solid #DCCFC1; border-radius: 11px;
    padding: 0 16px; font-size: 13px; font-weight: 600;
}
QPushButton#outlineBtn:hover { background: #F8F1E8; border-color: #CDBDAE; }
QPushButton#outlineBtn:pressed { background: #F2E8DC; }

QPushButton#askPrimaryBtn {
    background: #E55743; color: #FFFFFF; border: none; border-radius: 16px;
    padding: 0 18px; font-size: 13px; font-weight: 700;
}
QPushButton#askPrimaryBtn:hover { background: #D94A36; }
QPushButton#askPrimaryBtn:pressed { background: #C33E2C; }
QPushButton#askGhostBtn {
    background: #FFFDF9; color: #5C4E45; border: 1px solid #E0D0BE; border-radius: 16px;
    padding: 0 16px; font-size: 13px; font-weight: 600;
}
QPushButton#askGhostBtn:hover { background: #F8F1E8; border-color: #CDBDAE; }
QPushButton#askGhostBtn:pressed { background: #F2E8DC; }

QPushButton#toastClose {
    background: transparent; color: #9A8A7F; border: none; border-radius: 12px;
    font-size: 15px; font-weight: 600; padding: 0;
}
QPushButton#toastClose:hover { background: #F3E9DF; color: #2B2323; }
QPushButton#toastClose:pressed { background: #EADFD3; }

QPushButton#soundStyleBtn {
    background: #FFFDF9; color: #4A3D37; border: 1px solid #DCCFC1; border-radius: 11px;
    padding: 0 14px; font-size: 13px; font-weight: 600; text-align: left;
}
QPushButton#soundStyleBtn:hover { background: #F8F1E8; border-color: #CDBDAE; }
QPushButton#soundStyleBtn:pressed { background: #F2E8DC; }
QPushButton#soundStyleBtn:disabled { color: #B4A79D; background: #F8F3EC; border-color: #ECE3D9; }

QFrame#segContainer { background: #ECE2D6; border: none; border-radius: 18px; }
QPushButton#segTab {
    background: transparent; color: #837267; border: none; border-radius: 15px;
    padding: 0 20px; font-size: 13px; font-weight: 600;
}
QPushButton#segTab:hover { color: #4B3D36; }
QPushButton#segTab:checked { background: #FFFCF8; color: #2B2323; font-weight: 700; }
QLabel#periodLabel { font-size: 15px; font-weight: 700; color: #2B2323; }

/* ---------- 设置控件 ---------- */
QFrame#stepperBox { background: #FAF5EE; border: 1px solid #E5D9CB; border-radius: 11px; }
QPushButton#stepperBtn {
    background: transparent; border: none; border-radius: 8px; color: #6C5B50;
    font-size: 16px; font-weight: 700; padding: 0;
}
QPushButton#stepperBtn:hover { background: #EFE4D8; color: #2B2323; }
QPushButton#stepperBtn:pressed { background: #E7D9CA; }
QSpinBox#plainSpin {
    background: transparent; border: none; color: #2B2323;
    font-size: 14px; font-weight: 600; padding: 0;
}
QSpinBox#plainSpin::up-button, QSpinBox#plainSpin::down-button { width: 0px; height: 0px; border: none; }
QSpinBox#plainSpin:disabled { color: #B6A99F; }

QLabel#settingTitle { font-size: 14px; font-weight: 600; color: #2F2724; }
QLabel#settingDesc { font-size: 12px; color: #8F7F74; }

/* ---------- 滚动区 ---------- */
QScrollArea { background: transparent; border: none; }
QScrollArea > QWidget > QWidget { background: transparent; }
QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }
QScrollBar::handle:vertical { background: #D9CBBE; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: #C9B9AA; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
QScrollBar:horizontal { height: 0px; }

/* ---------- 提示、菜单与对话框 ---------- */
QToolTip {
    background: #2B2323; color: #FFF8F2; border: 1px solid #403534;
    padding: 6px 10px; font-size: 12px;
}
QMenu {
    background: #FFFCF8; border: 1px solid #DCCFC1; border-radius: 10px; padding: 6px;
}
QMenu::item { padding: 8px 26px 8px 16px; border-radius: 7px; color: #3B302B; font-size: 13px; }
QMenu::item:selected { background: #F6E8DF; color: #B53C29; }
QMenu::item:disabled { color: #B8AAA0; }
QMenu::separator { height: 1px; background: #EFE5DA; margin: 6px 10px; }

QDialog#ruleDialog { background: #F8F3EC; }
QPlainTextEdit#ruleEdit {
    background: #FAF5EE; border: 1px solid #E3D7CA; border-radius: 12px; padding: 10px;
    font-size: 13px; color: #2B2323; selection-background-color: #F06850;
}
QPlainTextEdit#ruleEdit:focus { background: #FFFFFF; border-color: #E55743; }
QMessageBox { background: #FFFCF8; }
QMessageBox QLabel { color: #2B2323; font-size: 13px; }
QMessageBox QPushButton {
    min-width: 82px; min-height: 34px; padding: 0 14px; border-radius: 10px;
    border: 1px solid #DCCFC1; background: #FFFDF9; color: #4A3D37; font-weight: 600;
}
QMessageBox QPushButton:hover { background: #F8F1E8; }
QMessageBox QPushButton:default { background: #E55743; color: #FFFFFF; border: none; }
QMessageBox QPushButton:default:hover { background: #D94A36; }
)QSS");
}

void apply(QApplication &app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setFont(font(13, 400));
    app.setStyleSheet(styleSheet());
}

} // namespace Theme