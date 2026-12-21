#include <QApplication>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QString title = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("测试窗口");
    QWidget w;
    w.setWindowTitle(title);
    w.resize(900, 560);
    auto *layout = new QVBoxLayout(&w);
    auto *label = new QLabel(QStringLiteral("测试用前台窗口（仅用于验证专注守护）\n%1").arg(title));
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet(QStringLiteral("font-size: 22px; color: #333;"));
    layout->addWidget(label);
    w.show();
    return app.exec();
}