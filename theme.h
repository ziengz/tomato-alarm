#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPixmap>
#include <QString>

class QApplication;

namespace Theme {

QColor tomato();
QColor tomatoDark();
QColor cream();
QColor ink();
QColor muted();
QColor leaf();

QFont font(int pixelSize, int weight = 400);
QPixmap appPixmap(int size);
QIcon appIcon();
QIcon navIcon(const QString &kind, const QColor &offColor, const QColor &onColor);
QPixmap dotPixmap(const QString &colorHex, int logicalSize = 16);

void apply(QApplication &app);
QString styleSheet();

} // namespace Theme