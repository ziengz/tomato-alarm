#include "mainwindow.h"
#include "theme.h"

#include <QApplication>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include <QSystemTrayIcon>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("TomatoFocus"));
    app.setApplicationName(QStringLiteral("TomatoAlarm"));
    app.setApplicationVersion(QStringLiteral("1.2.0"));
    app.setQuitOnLastWindowClosed(false);

    // 单实例：锁文件放在与 Storage 相同的数据目录，支持测试环境变量覆盖。
    QString dataDir = qEnvironmentVariable("TOMATO_ALARM_DATA_DIR").trimmed();
    if (dataDir.isEmpty())
        dataDir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data"));
    QDir().mkpath(dataDir);
    QLockFile lock(QDir(dataDir).filePath(QStringLiteral("tomato_alarm.lock")));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(150)) {
        QMessageBox box(QMessageBox::Information, QStringLiteral("番茄专注"),
                        QStringLiteral("番茄专注已经在运行了，请在系统托盘中查看。"),
                        QMessageBox::Ok);
        box.exec();
        return 0;
    }

    Theme::apply(app);

    const bool startMinimized = app.arguments().contains(QStringLiteral("--minimized"))
        || app.arguments().contains(QStringLiteral("-m"));
    MainWindow w(startMinimized);
    if (!(startMinimized && QSystemTrayIcon::isSystemTrayAvailable()))
        w.show();
    return app.exec();
}