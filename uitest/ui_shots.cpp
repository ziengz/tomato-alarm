#include "mainwindow.h"
#include "theme.h"
#include "widgets.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

#include <cstdio>
#include <cstdlib>

static void pump(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
    QCoreApplication::processEvents();
}

static QPushButton *buttonByText(QWidget *root, const QString &text, const QString &objName = QString())
{
    for (QPushButton *b : root->findChildren<QPushButton *>()) {
        if (!objName.isEmpty() && b->objectName() != objName)
            continue;
        if (b->text() == text)
            return b;
    }
    return nullptr;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("TomatoFocus"));
    app.setApplicationName(QStringLiteral("TomatoAlarm"));
    Theme::apply(app);
    const QString outDir = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(".");
    QDir().mkpath(outDir);

    MainWindow w(false);
    w.resize(1240, 830);
    w.show();
    pump(1100);

    auto save = [&](const QString &name) {
        pump(60);
        w.grab().save(QDir(outDir).filePath(name));
    };

    save("focus-guide.png");

    if (GuideOverlay *guide = w.findChild<GuideOverlay *>()) {
        QMetaObject::invokeMethod(guide, "dismissed", Qt::DirectConnection);
        guide->hide();
    }
    pump(150);
    save("focus-clean.png");

    QPushButton *chipMath = buttonByText(&w, QStringLiteral("学数学"), QStringLiteral("chip"));
    if (chipMath)
        chipMath->click();
    pump(150);
    save("focus-math.png");

    if (QPushButton *primary = w.findChild<QPushButton *>(QStringLiteral("primaryBtn"))) {
        primary->click();
        pump(1800);
        save("focus-running.png");
        primary->click(); // pause
        pump(400);
        save("focus-paused.png");
    }

    if (QPushButton *navStats = buttonByText(&w, QStringLiteral("数据统计")))
        navStats->click();
    pump(500);
    save("stats-day.png");

    if (QPushButton *week = buttonByText(&w, QStringLiteral("周"), QStringLiteral("segTab"))) {
        week->click();
        pump(400);
        save("stats-week.png");
    }
    if (QPushButton *month = buttonByText(&w, QStringLiteral("月"), QStringLiteral("segTab"))) {
        month->click();
        pump(400);
        save("stats-month.png");
    }

    if (QPushButton *navSettings = buttonByText(&w, QStringLiteral("偏好设置")))
        navSettings->click();
    pump(400);
    save("settings-top.png");
    if (QScrollArea *sc = w.findChild<QScrollArea *>(QStringLiteral("settingsScroll"))) {
        sc->verticalScrollBar()->setValue(sc->verticalScrollBar()->maximum());
        pump(250);
        save("settings-bottom.png");
        sc->verticalScrollBar()->setValue(0);
    }

    // 最小尺寸检查
    w.resize(1080, 750);
    pump(350);
    if (QPushButton *navFocus = buttonByText(&w, QStringLiteral("专注计时"))) {
        navFocus->click();
        pump(300);
        save("min-focus.png");
    }
    if (QPushButton *navStats2 = buttonByText(&w, QStringLiteral("数据统计"))) {
        navStats2->click();
        pump(400);
        save("min-stats-day.png");
    }
    if (QPushButton *navSettings2 = buttonByText(&w, QStringLiteral("偏好设置"))) {
        navSettings2->click();
        pump(400);
        save("min-settings.png");
    }

    // 新增：待确认 / 建议切换用途弹窗外观
    {
        AskPopup ask;
        ask.showAmbiguous(QStringLiteral("学数学"), QStringLiteral("gamer520.com · Switch520-Gamer520"));
        ask.setCountdown(8);
        pump(150);
        ask.grab().save(QDir(outDir).filePath(QStringLiteral("ask-ambiguous.png")));
        ask.hide();
        pump(80);
        ask.showSwitch(QStringLiteral("学英语"), QStringLiteral("学数学"), QStringLiteral("数学"),
                       QStringLiteral("高等数学 线性代数 完整教程 · 哔哩哔哩"));
        ask.setCountdown(10);
        pump(150);
        ask.grab().save(QDir(outDir).filePath(QStringLiteral("ask-switch.png")));
        ask.hide();
    }

    // 退出前避免会话记录被写入：直接用 _exit 风格跳过析构中的保存（本测试只为截图）
    std::fflush(nullptr);
    _Exit(0);
}