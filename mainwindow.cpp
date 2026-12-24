#include "mainwindow.h"

#include "sound.h"
#include "theme.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QDate>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <string>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

bool isAutoStartEnabled()
{
#ifdef Q_OS_WIN
    wchar_t buffer[1024];
    DWORD size = sizeof(buffer);
    const LONG r = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                L"TomatoAlarm", RRF_RT_REG_SZ, nullptr, buffer, &size);
    return r == ERROR_SUCCESS && size > sizeof(wchar_t) && buffer[0] != L'\0';
#else
    return false;
#endif
}

bool writeAutoStart(bool enabled)
{
#ifdef Q_OS_WIN
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    LONG result = ERROR_SUCCESS;
    if (enabled) {
        const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        const QString command = QStringLiteral("\"%1\" --minimized").arg(exe);
        const std::wstring wcmd = command.toStdWString();
        result = RegSetValueExW(key, L"TomatoAlarm", 0, REG_SZ,
                                reinterpret_cast<const BYTE *>(wcmd.c_str()),
                                DWORD((wcmd.size() + 1) * sizeof(wchar_t)));
    } else {
        result = RegDeleteValueW(key, L"TomatoAlarm");
        if (result == ERROR_FILE_NOT_FOUND)
            result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
#else
    Q_UNUSED(enabled);
    return false;
#endif
}

#ifdef Q_OS_WIN
qint64 inputIdleMilliseconds()
{
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(LASTINPUTINFO);
    if (!GetLastInputInfo(&lii))
        return 0;
    const DWORD diff = GetTickCount() - lii.dwTime; // 32 位差值自动处理约 49.7 天的回绕
    return qint64(diff);
}

QString processBaseNameForWindow(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid)
        return QString();
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return QString();
    wchar_t path[1024];
    DWORD size = 1024;
    QString name;
    if (QueryFullProcessImageNameW(h, 0, path, &size))
        name = QFileInfo(QString::fromWCharArray(path, int(size))).fileName().toLower();
    CloseHandle(h);
    return name;
}
#endif

QLabel *makeLabel(const QString &text, const QString &objName = QString(), QWidget *parent = nullptr)
{
    auto *l = new QLabel(text, parent);
    if (!objName.isEmpty())
        l->setObjectName(objName);
    return l;
}

QFrame *makeHLine(QWidget *parent = nullptr)
{
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("hline"));
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    line->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return line;
}

void setPill(QLabel *label, const QString &text, const QString &bg, const QString &fg,
             int height = 28, int fontPx = 12, int paddingH = 12,
             const QString &border = QStringLiteral("transparent"))
{
    if (!label)
        return;
    label->setText(text);
    label->setAlignment(Qt::AlignCenter);
    label->setFixedHeight(height);
    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    label->setStyleSheet(QStringLiteral(
        "QLabel { background:%1; color:%2; border:1px solid %3; border-radius:%4px; padding:0 %5px; font-size:%6px; font-weight:600; }")
                             .arg(bg, fg, border)
                             .arg(height / 2)
                             .arg(paddingH)
                             .arg(fontPx));
}

void clearLayout(QLayout *layout)
{
    if (!layout)
        return;
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            delete w;
        } else if (QLayout *child = item->layout()) {
            clearLayout(child);
            delete child;
        }
        delete item;
    }
}

QStringList parseRuleLines(const QString &text)
{
    QString t = text;
    t.replace(QChar(0xFF0C), QLatin1Char('\n'));
    t.replace(QLatin1Char(','), QLatin1Char('\n'));
    t.replace(QChar(0xFF1B), QLatin1Char('\n'));
    t.replace(QLatin1Char(';'), QLatin1Char('\n'));
    QStringList out;
    for (const QString &part : t.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString s = part.trimmed();
        if (!s.isEmpty() && !out.contains(s))
            out << s;
    }
    return out;
}

QWidget *makeEmptyState(const QString &line1, const QString &line2, QWidget *parent = nullptr)
{
    auto *w = new QWidget(parent);
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 10, 0, 10);
    v->setSpacing(4);
    v->addStretch(1);
    auto *a = makeLabel(line1);
    a->setAlignment(Qt::AlignCenter);
    a->setStyleSheet(QStringLiteral("font-size:12px; font-weight:600; color:#A09085;"));
    v->addWidget(a);
    auto *b = makeLabel(line2);
    b->setAlignment(Qt::AlignCenter);
    b->setWordWrap(true);
    b->setStyleSheet(QStringLiteral("font-size:11px; color:#B0A196;"));
    v->addWidget(b);
    v->addStretch(1);
    return w;
}

QPair<QDate, QDate> periodRange(int range, const QDate &cursor)
{
    if (range == 0)
        return qMakePair(cursor, cursor);
    if (range == 1) {
        const QDate start = cursor.addDays(1 - cursor.dayOfWeek());
        return qMakePair(start, start.addDays(6));
    }
    const QDate start(cursor.year(), cursor.month(), 1);
    return qMakePair(start, start.addMonths(1).addDays(-1));
}

QString periodTitle(int range, const QDate &start, const QDate &end)
{
    if (range == 0)
        return Model::formatDateCn(start);
    if (range == 1) {
        if (start.month() == end.month())
            return QStringLiteral("%1年%2月%3日 – %4日").arg(start.year()).arg(start.month()).arg(start.day()).arg(end.day());
        if (start.year() == end.year())
            return QStringLiteral("%1年%2月%3日 – %4月%5日").arg(start.year()).arg(start.month()).arg(start.day()).arg(end.month()).arg(end.day());
        return QStringLiteral("%1年%2月%3日 – %4年%5月%6日")
            .arg(start.year()).arg(start.month()).arg(start.day())
            .arg(end.year()).arg(end.month()).arg(end.day());
    }
    return QStringLiteral("%1年%2月").arg(start.year()).arg(start.month());
}

} // namespace

/* ========================================================================== */
/* 构造与析构                                                                 */
/* ========================================================================== */

MainWindow::MainWindow(bool startMinimized, QWidget *parent)
    : QMainWindow(parent)
    , m_storage()
    , m_uiDate(QDate::currentDate())
    , m_cursorDate(QDate::currentDate())
{
    Q_UNUSED(startMinimized);
    m_settings = m_storage.loadSettings();
    m_sessions = m_storage.loadSessions();
    m_selectedDurationMin = qBound(1, m_settings.defaultFocusMin, 180);
    m_totalMs = qint64(m_selectedDurationMin) * 60000;
    m_remainingMs = m_totalMs;

    setWindowTitle(QStringLiteral("番茄专注"));
    setWindowIcon(Theme::appIcon());
    setMinimumSize(1080, 750);
    resize(1240, 830);

    m_tickTimer = new QTimer(this);
    m_tickTimer->setInterval(1000);
    m_tickTimer->setTimerType(Qt::CoarseTimer);
    connect(m_tickTimer, &QTimer::timeout, this, &MainWindow::onTick);

    m_idleTimer = new QTimer(this);
    m_idleTimer->setInterval(2000);
    m_idleTimer->setTimerType(Qt::CoarseTimer);
    connect(m_idleTimer, &QTimer::timeout, this, &MainWindow::onIdleNudgeCheck);

    m_dayTimer = new QTimer(this);
    m_dayTimer->setInterval(60000);
    connect(m_dayTimer, &QTimer::timeout, this, [this]() {
        if (QDate::currentDate() != m_uiDate)
            refreshAll();
    });

    m_loading = true;
    buildUi();
    refreshDurationChips();
    buildTray();
    initGuard();
    connectSignals();
    refreshSettingsUi();
    m_loading = false;
    refreshAll();
    m_dayTimer->start();

    // 空闲时把本地合成的提示音预生成好，第一次触发不再有生成延迟。
    QTimer::singleShot(1200, this, []() { Sound::warmUp(); });

    QTimer::singleShot(500, this, [this]() {
        if (!m_settings.guideSeen && isVisible() && m_stack->currentIndex() == 0)
            showGuideNow();
    });
}

MainWindow::~MainWindow()
{
    if (m_tickTimer)
        m_tickTimer->stop();
    if (m_dayTimer)
        m_dayTimer->stop();
}

void MainWindow::initGuard()
{
    m_guard = new GuardService(this);
    connect(m_guard, &GuardService::sampleReady, this, &MainWindow::handleGuardSample);
    connect(m_guard, &GuardService::enforcementFinished, this, &MainWindow::handleEnforcementFinished);
}

/* ========================================================================== */
/* UI 构建                                                                    */
/* ========================================================================== */

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("appRoot"));
    auto *root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    root->addWidget(buildSidebar());

    auto *right = new QWidget(central);
    right->setObjectName(QStringLiteral("appRoot"));
    auto *rightLay = new QVBoxLayout(right);
    rightLay->setContentsMargins(28, 16, 28, 20);
    rightLay->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);
    auto *titleCol = new QVBoxLayout;
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    m_pageTitle = makeLabel(QStringLiteral("专注计时"), QStringLiteral("pageTitle"));
    m_pageSubtitle = makeLabel(QStringLiteral("给这段时间一个名字，然后心无旁骛地开始"), QStringLiteral("pageSubtitle"));
    titleCol->addWidget(m_pageTitle);
    titleCol->addWidget(m_pageSubtitle);
    header->addLayout(titleCol);
    header->addStretch(1);

    m_headerDate = new QLabel;
    setPill(m_headerDate, Model::formatHeaderDate(QDate::currentDate()), QStringLiteral("#FFFCF8"),
            QStringLiteral("#7A695E"), 32, 12, 14, QStringLiteral("#E8DCD0"));
    m_headerGuard = new QLabel;
    header->addWidget(m_headerDate, 0, Qt::AlignVCenter);
    header->addWidget(m_headerGuard, 0, Qt::AlignVCenter);
    rightLay->addLayout(header);

    m_stack = new QStackedWidget(right);
    m_stack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_stack->addWidget(buildFocusPage());
    m_stack->addWidget(buildStatsPage());
    m_stack->addWidget(buildSettingsPage());
    rightLay->addWidget(m_stack, 1);

    root->addWidget(right, 1);
    setCentralWidget(central);

    m_popup = new WarningPopup(this);
    connect(m_popup, &WarningPopup::trustRequested, this, &MainWindow::trustCurrentPage);

    m_askPopup = new AskPopup(this);
    connect(m_askPopup, &AskPopup::primaryRequested, this, &MainWindow::onAskPrimary);
    connect(m_askPopup, &AskPopup::secondaryRequested, this, &MainWindow::onAskSecondary);

    m_toast = new ToastPopup(this);
}

QWidget *MainWindow::buildSidebar()
{
    auto *side = new QFrame;
    side->setObjectName(QStringLiteral("sidebar"));
    side->setFixedWidth(212);
    auto *lay = new QVBoxLayout(side);
    lay->setContentsMargins(20, 26, 16, 18);
    lay->setSpacing(6);

    auto *brandRow = new QHBoxLayout;
    brandRow->setContentsMargins(0, 0, 0, 0);
    brandRow->setSpacing(10);
    auto *logo = new QLabel;
    logo->setFixedSize(44, 44);
    logo->setPixmap(Theme::appPixmap(44));
    logo->setAlignment(Qt::AlignCenter);
    auto *brandCol = new QVBoxLayout;
    brandCol->setContentsMargins(0, 2, 0, 2);
    brandCol->setSpacing(1);
    auto *brandTitle = makeLabel(QStringLiteral("番茄专注"), QStringLiteral("brandTitle"));
    auto *brandSub = makeLabel(QStringLiteral("FOCUS STUDIO"), QStringLiteral("brandSub"));
    QFont subFont = Theme::font(10, 600);
    subFont.setLetterSpacing(QFont::AbsoluteSpacing, 1.6);
    brandSub->setFont(subFont);
    brandCol->addWidget(brandTitle);
    brandCol->addWidget(brandSub);
    brandRow->addWidget(logo);
    brandRow->addLayout(brandCol, 1);
    lay->addLayout(brandRow);
    lay->addSpacing(24);

    lay->addWidget(makeLabel(QStringLiteral("工 作 台"), QStringLiteral("sideCaption")));
    lay->addSpacing(4);

    const QString titles[3] = {QStringLiteral("专注计时"), QStringLiteral("数据统计"), QStringLiteral("偏好设置")};
    const QString icons[3] = {QStringLiteral("timer"), QStringLiteral("stats"), QStringLiteral("settings")};
    for (int i = 0; i < 3; ++i) {
        auto *btn = new QPushButton(titles[i], side);
        btn->setObjectName(QStringLiteral("navButton"));
        btn->setCheckable(true);
        btn->setAutoExclusive(true);
        btn->setFixedHeight(46);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setIcon(Theme::navIcon(icons[i], QColor("#B6A69C"), QColor("#FFFFFF")));
        btn->setIconSize(QSize(20, 20));
        connect(btn, &QPushButton::clicked, this, [this, i]() { showPage(i); });
        m_nav[i] = btn;
        lay->addWidget(btn);
    }
    m_nav[0]->setChecked(true);

    lay->addStretch(1);

    auto *card = new QFrame(side);
    card->setObjectName(QStringLiteral("sidebarCard"));
    auto *cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(16, 14, 16, 13);
    cardLay->setSpacing(4);
    cardLay->addWidget(makeLabel(QStringLiteral("今日已专注"), QStringLiteral("sideCardCaption")));
    m_sideToday = makeLabel(QStringLiteral("0 分钟"), QStringLiteral("sideCardValue"));
    cardLay->addWidget(m_sideToday);
    cardLay->addSpacing(2);
    cardLay->addWidget(makeLabel(QStringLiteral("离线判定 · 不联网 · 不上传"), QStringLiteral("sideCardFoot")));
    lay->addWidget(card);
    lay->addSpacing(8);

    auto *ver = makeLabel(QStringLiteral("v1.2.0  ·  本地运行"), QStringLiteral("sideCardFoot"));
    ver->setAlignment(Qt::AlignCenter);
    lay->addWidget(ver);
    return side;
}

QWidget *MainWindow::buildFocusPage()
{
    m_focusPage = new QWidget;
    auto *pageLay = new QHBoxLayout(m_focusPage);
    pageLay->setContentsMargins(0, 0, 0, 0);
    pageLay->setSpacing(18);

    // ---------------- 左侧：计时卡 ----------------
    auto *timerCard = new QFrame(m_focusPage);
    timerCard->setObjectName(QStringLiteral("card"));
    timerCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *tLay = new QVBoxLayout(timerCard);
    tLay->setContentsMargins(26, 18, 26, 18);
    tLay->setSpacing(8);

    auto *purposeHead = new QHBoxLayout;
    purposeHead->setContentsMargins(0, 0, 0, 0);
    auto *purposeCaption = makeLabel(QStringLiteral("专注用途"));
    purposeCaption->setStyleSheet(QStringLiteral("font-size:12px; font-weight:600; color:#7D6C61;"));
    purposeHead->addWidget(purposeCaption);
    purposeHead->addStretch(1);
    purposeHead->addWidget(makeLabel(QStringLiteral("可自定义 · 默认「学习」"), QStringLiteral("tinyHint")));
    tLay->addLayout(purposeHead);

    m_purposeEdit = new QLineEdit(timerCard);
    m_purposeEdit->setObjectName(QStringLiteral("purposeEdit"));
    m_purposeEdit->setMaxLength(24);
    m_purposeEdit->setFixedHeight(48);
    m_purposeEdit->setText(QStringLiteral("学习"));
    m_purposeEdit->setPlaceholderText(QStringLiteral("给这次专注起个名字，如 学数学"));
    m_purposeColorAction = m_purposeEdit->addAction(Theme::dotPixmap(Model::colorHexForTask(QStringLiteral("学习")), 16),
                                                    QLineEdit::LeadingPosition);
    tLay->addWidget(m_purposeEdit);

    auto *chipsRow = new QHBoxLayout;
    chipsRow->setContentsMargins(0, 0, 0, 0);
    chipsRow->setSpacing(6);
    m_presetGroup = new QButtonGroup(this);
    m_presetGroup->setExclusive(true);
    const QStringList presets = {QStringLiteral("学习"), QStringLiteral("学数学"), QStringLiteral("学英语"),
                                 QStringLiteral("写代码"), QStringLiteral("读论文"), QStringLiteral("备考")};
    for (int i = 0; i < presets.size(); ++i) {
        const QString name = presets.at(i);
        auto *chip = new QPushButton(name, timerCard);
        chip->setObjectName(QStringLiteral("chip"));
        chip->setCheckable(true);
        chip->setFixedHeight(28);
        chip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        chip->setCursor(Qt::PointingHandCursor);
        m_presetGroup->addButton(chip, i);
        if (name == QStringLiteral("学习"))
            chip->setChecked(true);
        connect(chip, &QPushButton::clicked, this, [this, name]() { applyPreset(name); });
        m_presetChips.append(chip);
        chipsRow->addWidget(chip);
    }
    tLay->addLayout(chipsRow);

    tLay->addStretch(1);

    auto *ringRow = new QHBoxLayout;
    ringRow->setContentsMargins(0, 0, 0, 0);
    ringRow->addStretch(1);
    m_ring = new TimerRing(timerCard);
    ringRow->addWidget(m_ring);
    ringRow->addStretch(1);
    tLay->addLayout(ringRow);

    tLay->addStretch(1);

    auto *durWrap = new QWidget(timerCard);
    auto *durOuter = new QHBoxLayout(durWrap);
    durOuter->setContentsMargins(0, 0, 0, 0);
    durOuter->setSpacing(0);
    durOuter->addStretch(1);
    m_durationLayout = new QHBoxLayout;
    m_durationLayout->setContentsMargins(0, 0, 0, 0);
    m_durationLayout->setSpacing(8);
    durOuter->addLayout(m_durationLayout);
    durOuter->addStretch(1);
    tLay->addWidget(durWrap);
    m_durationGroup = new QButtonGroup(this);
    m_durationGroup->setExclusive(true);

    auto *btnRow = new QHBoxLayout;
    btnRow->setContentsMargins(0, 4, 0, 0);
    btnRow->setSpacing(12);
    btnRow->addStretch(1);
    m_primaryBtn = new QPushButton(QStringLiteral("开始专注"), timerCard);
    m_primaryBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_primaryBtn->setFixedHeight(46);
    m_primaryBtn->setMinimumWidth(176);
    m_primaryBtn->setCursor(Qt::PointingHandCursor);
    m_endBtn = new QPushButton(QStringLiteral("结束本轮"), timerCard);
    m_endBtn->setObjectName(QStringLiteral("secondaryBtn"));
    m_endBtn->setFixedHeight(46);
    m_endBtn->setMinimumWidth(116);
    m_endBtn->setCursor(Qt::PointingHandCursor);
    m_endBtn->setEnabled(false);
    btnRow->addWidget(m_primaryBtn);
    btnRow->addWidget(m_endBtn);
    btnRow->addStretch(1);
    tLay->addLayout(btnRow);

    // ---------------- 右侧：概览 / 最近 / 守护 ----------------
    auto *rightCol = new QWidget(m_focusPage);
    auto *rLay = new QVBoxLayout(rightCol);
    rLay->setContentsMargins(0, 0, 0, 0);
    rLay->setSpacing(16);

    // 今日概览
    auto *overviewCard = new QFrame(rightCol);
    overviewCard->setObjectName(QStringLiteral("card"));
    auto *oLay = new QVBoxLayout(overviewCard);
    oLay->setContentsMargins(22, 16, 22, 16);
    oLay->setSpacing(8);
    auto *oTop = new QHBoxLayout;
    oTop->setContentsMargins(0, 0, 0, 0);
    oTop->addWidget(makeLabel(QStringLiteral("今日概览"), QStringLiteral("sectionTitle")));
    oTop->addStretch(1);
    m_overviewDate = makeLabel(QString(), QStringLiteral("tinyHint"));
    oTop->addWidget(m_overviewDate);
    oLay->addLayout(oTop);

    auto *metrics = new QHBoxLayout;
    metrics->setContentsMargins(0, 0, 0, 0);
    metrics->setSpacing(8);
    auto addMetric = [&](QLabel *&valueLabel, const QString &caption) {
        auto *col = new QVBoxLayout;
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(1);
        valueLabel = makeLabel(QStringLiteral("0"), QStringLiteral("metricValue"));
        auto *cap = makeLabel(caption, QStringLiteral("metricCaption"));
        col->addWidget(valueLabel);
        col->addWidget(cap);
        metrics->addLayout(col, 1);
    };
    addMetric(m_overviewMinutes, QStringLiteral("专注时长"));
    addMetric(m_overviewTomatoes, QStringLiteral("完成番茄"));
    addMetric(m_overviewDistract, QStringLiteral("分心时长"));
    oLay->addLayout(metrics);
    rLay->addWidget(overviewCard, 0);

    // 最近专注
    auto *recentCard = new QFrame(rightCol);
    recentCard->setObjectName(QStringLiteral("card"));
    recentCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    recentCard->setMinimumHeight(168);
    auto *rcLay = new QVBoxLayout(recentCard);
    rcLay->setContentsMargins(22, 16, 22, 14);
    rcLay->setSpacing(6);
    auto *rcTop = new QHBoxLayout;
    rcTop->setContentsMargins(0, 0, 0, 0);
    rcTop->addWidget(makeLabel(QStringLiteral("最近专注"), QStringLiteral("sectionTitle")));
    rcTop->addStretch(1);
    m_recentCount = makeLabel(QStringLiteral("今日"), QStringLiteral("tinyHint"));
    rcTop->addWidget(m_recentCount);
    rcLay->addLayout(rcTop);

    auto *recentBody = new QWidget(recentCard);
    m_recentLayout = new QVBoxLayout(recentBody);
    m_recentLayout->setContentsMargins(0, 2, 0, 0);
    m_recentLayout->setSpacing(2);
    rcLay->addWidget(recentBody, 1);
    rLay->addWidget(recentCard, 1);

    // 专注守护
    auto *guardCard = new QFrame(rightCol);
    guardCard->setObjectName(QStringLiteral("card"));
    auto *gLay = new QVBoxLayout(guardCard);
    gLay->setContentsMargins(22, 16, 22, 16);
    gLay->setSpacing(5);

    auto *gTop = new QHBoxLayout;
    gTop->setContentsMargins(0, 0, 0, 0);
    gTop->addWidget(makeLabel(QStringLiteral("专注守护"), QStringLiteral("sectionTitle")));
    gTop->addStretch(1);
    m_guardPill = new QLabel;
    gTop->addWidget(m_guardPill, 0, Qt::AlignVCenter);
    gLay->addLayout(gTop);
    gLay->addSpacing(2);

    gLay->addWidget(makeLabel(QStringLiteral("当前前台"), QStringLiteral("tinyHint")));
    auto *winRow = new QHBoxLayout;
    winRow->setContentsMargins(0, 0, 0, 0);
    winRow->setSpacing(6);
    m_guardDot = new QLabel(guardCard);
    m_guardDot->setFixedSize(12, 12);
    m_guardDot->setPixmap(Theme::dotPixmap(QStringLiteral("#B8A99E"), 12));
    m_guardWindow = new ElidedLabel(guardCard);
    m_guardWindow->setStyleSheet(QStringLiteral("font-size:13px; font-weight:600; color:#2F2724;"));
    winRow->addWidget(m_guardDot, 0, Qt::AlignVCenter);
    winRow->addWidget(m_guardWindow, 1);
    gLay->addLayout(winRow);

    auto *judgeRow = new QHBoxLayout;
    judgeRow->setContentsMargins(0, 0, 0, 0);
    judgeRow->setSpacing(6);
    m_guardDecision = new QLabel(guardCard);
    m_guardDecision->setStyleSheet(QStringLiteral("font-size:11px; font-weight:700; color:#8A7A70;"));
    m_guardDecision->hide();
    m_guardReason = new ElidedLabel(guardCard);
    m_guardReason->setStyleSheet(QStringLiteral("font-size:11px; color:#8F7F74;"));
    judgeRow->addWidget(m_guardDecision, 0, Qt::AlignVCenter);
    judgeRow->addWidget(m_guardReason, 1);
    gLay->addLayout(judgeRow);

    gLay->addSpacing(3);
    gLay->addWidget(makeHLine(guardCard));
    gLay->addSpacing(3);

    auto *budgetRow = new QHBoxLayout;
    budgetRow->setContentsMargins(0, 0, 0, 0);
    budgetRow->setSpacing(8);
    auto *budgetCaption = makeLabel(QStringLiteral("分心额度（本轮累计）"));
    budgetCaption->setStyleSheet(QStringLiteral("font-size:12px; font-weight:600; color:#5F5047;"));
    m_budgetLabel = makeLabel(QStringLiteral("剩余 05:00"));
    m_budgetLabel->setStyleSheet(QStringLiteral("font-size:12px; font-weight:700; color:#5F5047;"));
    budgetRow->addWidget(budgetCaption);
    budgetRow->addStretch(1);
    budgetRow->addWidget(m_budgetLabel);
    gLay->addLayout(budgetRow);

    m_budgetBar = new QProgressBar(guardCard);
    m_budgetBar->setObjectName(QStringLiteral("budgetBar"));
    m_budgetBar->setTextVisible(false);
    m_budgetBar->setFixedHeight(8);
    m_budgetBar->setRange(0, 1000);
    m_budgetBar->setValue(1000);
    gLay->addWidget(m_budgetBar);

    m_budgetHint = makeLabel(QString(), QStringLiteral("tinyHint"));
    m_budgetHint->setWordWrap(true);
    m_budgetHint->setMinimumHeight(34);
    m_budgetHint->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    gLay->addWidget(m_budgetHint);
    rLay->addWidget(guardCard, 0);

    pageLay->addWidget(timerCard, 58);
    pageLay->addWidget(rightCol, 42);

    m_guide = new GuideOverlay(m_focusPage, m_purposeEdit);
    m_guide->hide();
    connect(m_guide, &GuideOverlay::dismissed, this, [this]() {
        m_settings.guideSeen = true;
        m_storage.saveSettings(m_settings);
    });
    return m_focusPage;
}

QWidget *MainWindow::buildStatsPage()
{
    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);

    // 顶部控制条
    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(8);
    auto *seg = new QFrame(page);
    seg->setObjectName(QStringLiteral("segContainer"));
    auto *segLay = new QHBoxLayout(seg);
    segLay->setContentsMargins(3, 3, 3, 3);
    segLay->setSpacing(2);
    auto *rangeGroup = new QButtonGroup(this);
    rangeGroup->setExclusive(true);
    const QString rangeNames[3] = {QStringLiteral("日"), QStringLiteral("周"), QStringLiteral("月")};
    for (int i = 0; i < 3; ++i) {
        auto *b = new QPushButton(rangeNames[i], seg);
        b->setObjectName(QStringLiteral("segTab"));
        b->setCheckable(true);
        b->setFixedHeight(32);
        b->setMinimumWidth(68);
        b->setCursor(Qt::PointingHandCursor);
        rangeGroup->addButton(b, i);
        segLay->addWidget(b);
        m_segBtns[i] = b;
        connect(b, &QPushButton::clicked, this, [this, i]() {
            m_statsRange = i;
            refreshStats();
        });
    }
    m_segBtns[0]->setChecked(true);
    top->addWidget(seg, 0, Qt::AlignVCenter);
    top->addStretch(1);

    m_prevBtn = new QPushButton(QStringLiteral("‹"), page);
    m_prevBtn->setObjectName(QStringLiteral("iconBtn"));
    m_prevBtn->setFixedSize(34, 34);
    m_prevBtn->setCursor(Qt::PointingHandCursor);
    m_prevBtn->setToolTip(QStringLiteral("上一个周期"));
    m_periodLabel = makeLabel(QString(), QStringLiteral("periodLabel"));
    m_periodLabel->setAlignment(Qt::AlignCenter);
    m_periodLabel->setMinimumWidth(238);
    m_nextBtn = new QPushButton(QStringLiteral("›"), page);
    m_nextBtn->setObjectName(QStringLiteral("iconBtn"));
    m_nextBtn->setFixedSize(34, 34);
    m_nextBtn->setCursor(Qt::PointingHandCursor);
    m_nextBtn->setToolTip(QStringLiteral("下一个周期"));
    m_todayBtn = new QPushButton(QStringLiteral("今天"), page);
    m_todayBtn->setObjectName(QStringLiteral("miniBtn"));
    m_todayBtn->setFixedHeight(34);
    m_todayBtn->setMinimumWidth(58);
    m_todayBtn->setCursor(Qt::PointingHandCursor);
    top->addWidget(m_prevBtn, 0, Qt::AlignVCenter);
    top->addWidget(m_periodLabel, 0, Qt::AlignVCenter);
    top->addWidget(m_nextBtn, 0, Qt::AlignVCenter);
    top->addWidget(m_todayBtn, 0, Qt::AlignVCenter);
    lay->addLayout(top);

    // 指标卡
    auto *metrics = new QHBoxLayout;
    metrics->setContentsMargins(0, 0, 0, 0);
    metrics->setSpacing(12);
    const QString captions[4] = {QStringLiteral("专注时长"), QStringLiteral("完成番茄"),
                                 QStringLiteral("分心时长"), QStringLiteral("用途数量")};
    for (int i = 0; i < 4; ++i) {
        auto *card = new QFrame(page);
        card->setObjectName(QStringLiteral("metricCard"));
        card->setFixedHeight(80);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(18, 10, 18, 10);
        cl->setSpacing(1);
        m_metricValues[i] = makeLabel(QStringLiteral("0"), QStringLiteral("metricValue"));
        cl->addWidget(m_metricValues[i]);
        cl->addWidget(makeLabel(captions[i], QStringLiteral("metricCaption")));
        metrics->addWidget(card, 1);
    }
    lay->addLayout(metrics);

    // 主内容
    auto *content = new QHBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->setSpacing(14);

    // 左：饼图
    auto *pieCard = new QFrame(page);
    pieCard->setObjectName(QStringLiteral("card"));
    auto *pLay = new QVBoxLayout(pieCard);
    pLay->setContentsMargins(20, 16, 20, 16);
    pLay->setSpacing(4);
    auto *pTop = new QHBoxLayout;
    pTop->setContentsMargins(0, 0, 0, 0);
    pTop->addWidget(makeLabel(QStringLiteral("用途分布"), QStringLiteral("sectionTitle")));
    pTop->addStretch(1);
    pTop->addWidget(makeLabel(QStringLiteral("按闹钟名称汇总"), QStringLiteral("tinyHint")));
    pLay->addLayout(pTop);

    m_donut = new DonutChart(pieCard);
    m_donut->setFixedHeight(216);
    pLay->addWidget(m_donut);

    m_legendScroll = new QScrollArea(pieCard);
    m_legendScroll->setWidgetResizable(true);
    m_legendScroll->setFrameShape(QFrame::NoFrame);
    m_legendScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_legendScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_legendContainer = new QWidget;
    m_legendLayout = new QVBoxLayout(m_legendContainer);
    m_legendLayout->setContentsMargins(0, 2, 4, 2);
    m_legendLayout->setSpacing(2);
    m_legendScroll->setWidget(m_legendContainer);
    pLay->addWidget(m_legendScroll, 1);

    // 右：趋势 + 记录
    auto *rightCol = new QWidget(page);
    auto *rLay = new QVBoxLayout(rightCol);
    rLay->setContentsMargins(0, 0, 0, 0);
    rLay->setSpacing(12);

    auto *trendCard = new QFrame(rightCol);
    trendCard->setObjectName(QStringLiteral("card"));
    trendCard->setFixedHeight(212);
    auto *tLay = new QVBoxLayout(trendCard);
    tLay->setContentsMargins(20, 14, 20, 10);
    tLay->setSpacing(2);
    auto *tTop = new QHBoxLayout;
    tTop->setContentsMargins(0, 0, 0, 0);
    tTop->addWidget(makeLabel(QStringLiteral("专注趋势"), QStringLiteral("sectionTitle")));
    tTop->addStretch(1);
    m_trendHint = makeLabel(QString(), QStringLiteral("tinyHint"));
    tTop->addWidget(m_trendHint);
    tLay->addLayout(tTop);
    m_barChart = new BarChartWidget(trendCard);
    tLay->addWidget(m_barChart, 1);

    auto *recordsCard = new QFrame(rightCol);
    recordsCard->setObjectName(QStringLiteral("card"));
    auto *recLay = new QVBoxLayout(recordsCard);
    recLay->setContentsMargins(20, 14, 20, 12);
    recLay->setSpacing(4);
    auto *recTop = new QHBoxLayout;
    recTop->setContentsMargins(0, 0, 0, 0);
    recTop->addWidget(makeLabel(QStringLiteral("专注记录"), QStringLiteral("sectionTitle")));
    recTop->addStretch(1);
    m_recordsCount = makeLabel(QString(), QStringLiteral("tinyHint"));
    recTop->addWidget(m_recordsCount);
    recLay->addLayout(recTop);

    m_recordsScroll = new QScrollArea(recordsCard);
    m_recordsScroll->setWidgetResizable(true);
    m_recordsScroll->setFrameShape(QFrame::NoFrame);
    m_recordsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recordsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_recordsContainer = new QWidget;
    m_recordsLayout = new QVBoxLayout(m_recordsContainer);
    m_recordsLayout->setContentsMargins(0, 2, 4, 2);
    m_recordsLayout->setSpacing(0);
    m_recordsScroll->setWidget(m_recordsContainer);
    recLay->addWidget(m_recordsScroll, 1);

    rLay->addWidget(trendCard, 0);
    rLay->addWidget(recordsCard, 1);

    content->addWidget(pieCard, 4);
    content->addWidget(rightCol, 6);
    lay->addLayout(content, 1);
    return page;
}

QWidget *MainWindow::buildSettingsPage()
{
    auto *scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *content = new QWidget;
    auto *lay = new QVBoxLayout(content);
    lay->setContentsMargins(0, 0, 8, 8);
    lay->setSpacing(12);

    auto addRow = [&](QVBoxLayout *cardLay, const QString &title, const QString &desc, QWidget *control, bool line) {
        auto *row = new QWidget;
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 3, 0, 3);
        rl->setSpacing(16);
        auto *left = new QVBoxLayout;
        left->setContentsMargins(0, 0, 0, 0);
        left->setSpacing(3);
        left->addWidget(makeLabel(title, QStringLiteral("settingTitle")));
        auto *d = makeLabel(desc, QStringLiteral("settingDesc"));
        d->setWordWrap(true);
        left->addWidget(d);
        auto *leftWrap = new QWidget(row);
        leftWrap->setLayout(left);
        leftWrap->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        rl->addWidget(leftWrap, 1);
        rl->addWidget(control, 0, Qt::AlignVCenter);
        cardLay->addWidget(row);
        if (line)
            cardLay->addWidget(makeHLine());
    };

    auto makeCard = [&](const QString &title, const QString &desc) -> QPair<QFrame *, QVBoxLayout *> {
        auto *card = new QFrame(content);
        card->setObjectName(QStringLiteral("card"));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(24, 18, 24, 18);
        cl->setSpacing(12);
        cl->addWidget(makeLabel(title, QStringLiteral("sectionTitle")));
        auto *d = makeLabel(desc, QStringLiteral("hint"));
        d->setWordWrap(true);
        cl->addWidget(d);
        cl->addSpacing(2);
        return qMakePair(card, cl);
    };

    // ---------- 计时偏好 ----------
    {
        auto cardPair = makeCard(QStringLiteral("计时偏好"), QStringLiteral("控制每一颗番茄的长度，以及完成时的提醒方式。"));
        QFrame *card = cardPair.first;
        QVBoxLayout *cl = cardPair.second;
        m_focusStepper = new NumberStepper;
        m_focusStepper->setRange(1, 180);
        m_focusStepper->setSingleStep(1);
        m_focusStepper->setSuffix(QStringLiteral(" 分钟"));
        addRow(cl, QStringLiteral("默认专注时长"),
               QStringLiteral("开始新专注时默认使用的番茄长度，也可以在专注页直接切换 15 / 25 / 45 / 60 分钟。"),
               m_focusStepper, true);

        m_soundToggle = new ToggleSwitch;
        addRow(cl, QStringLiteral("完成提醒与提示音"),
               QStringLiteral("本轮结束时在右下角弹出「番茄已结束」提示卡，并播放所选提示音；同一开关也控制分心警告与静止提醒的提示音。"),
               m_soundToggle, true);

        auto *soundCtl = new QWidget;
        auto *scLay = new QHBoxLayout(soundCtl);
        scLay->setContentsMargins(0, 0, 0, 0);
        scLay->setSpacing(8);
        m_soundStyleBtn = new QPushButton(soundCtl);
        m_soundStyleBtn->setObjectName(QStringLiteral("soundStyleBtn"));
        m_soundStyleBtn->setMinimumWidth(150);
        m_soundStyleBtn->setFixedHeight(36);
        m_soundStyleBtn->setCursor(Qt::PointingHandCursor);
        m_soundStyleBtn->setText(Sound::styleLabel(m_settings.soundStyle) + QStringLiteral("  ▾"));
        m_soundStyleBtn->setToolTip(Sound::styleDesc(m_settings.soundStyle));
        m_soundPreviewBtn = new QPushButton(QStringLiteral("试听"), soundCtl);
        m_soundPreviewBtn->setObjectName(QStringLiteral("outlineBtn"));
        m_soundPreviewBtn->setFixedHeight(36);
        m_soundPreviewBtn->setMinimumWidth(66);
        m_soundPreviewBtn->setCursor(Qt::PointingHandCursor);
        scLay->addWidget(m_soundStyleBtn);
        scLay->addWidget(m_soundPreviewBtn);
        addRow(cl, QStringLiteral("提示音风格"),
               QStringLiteral("全部由程序本地合成（不联网、不依赖外部音频文件），切换时会自动试听，也可以随时点「试听」。"),
               soundCtl, false);
        lay->addWidget(card);
    }

    // ---------- 专注守护 ----------
    {
        auto cardPair = makeCard(QStringLiteral("专注守护"),
                                 QStringLiteral("专注时离线识别屏幕最顶层应用与浏览器当前标签页，全程不联网、不调用 AI、不读取网页正文。"));
        QFrame *card = cardPair.first;
        QVBoxLayout *cl = cardPair.second;
        m_guardToggle = new ToggleSwitch;
        addRow(cl, QStringLiteral("启用分心守护"),
               QStringLiteral("关闭后只保留倒计时与统计，不再检测前台内容，也不会弹出提醒或关闭应用。"),
               m_guardToggle, true);

        m_warnStepper = new NumberStepper;
        m_warnStepper->setRange(1, 30);
        m_warnStepper->setSingleStep(1);
        m_warnStepper->setSuffix(QStringLiteral(" 分钟"));
        addRow(cl, QStringLiteral("累计分心阈值"),
               QStringLiteral("同一轮专注中，分心时间按累计值计算；累计达到该值后自动关闭干扰页面或应用。关闭内容不会重置已用额度。"),
               m_warnStepper, true);

        m_rulesBtn = new QPushButton(QStringLiteral("管理规则…"));
        m_rulesBtn->setObjectName(QStringLiteral("outlineBtn"));
        m_rulesBtn->setFixedHeight(36);
        m_rulesBtn->setMinimumWidth(116);
        m_rulesBtn->setCursor(Qt::PointingHandCursor);
        addRow(cl, QStringLiteral("判定规则与手动纠错"),
               QStringLiteral("始终信任或始终屏蔽某个程序/网站；弹窗里的「这是学习内容」可临时纠错当前页面。"),
               m_rulesBtn, false);

        m_rulesSummary = makeLabel(QString(), QStringLiteral("tinyHint"));
        cl->addWidget(m_rulesSummary);
        cl->addWidget(makeHLine());
        auto *foot = makeLabel(
            QStringLiteral("判定顺序：应用指纹 → 站点与页面类型 → 中英文概念语义 → 你的信任/屏蔽名单。游戏只认进程指纹，标题里出现“学习”也不会翻案；未收录应用一律按中性处理、不计数，避免误伤。"),
            QStringLiteral("footnote"));
        foot->setWordWrap(true);
        cl->addWidget(foot);
        lay->addWidget(card);
    }

    // ---------- 静止画面提醒 ----------
    {
        auto cardPair = makeCard(QStringLiteral("静止画面提醒"),
                                 QStringLiteral("专注时，如果同一个窗口画面长时间没有变化、键盘鼠标也没有操作（比如拿起手机忘了回来），会在右下角给一句鼓励并轻响一声；只提醒，不会关闭或暂停任何内容。"));
        QFrame *card = cardPair.first;
        QVBoxLayout *cl = cardPair.second;
        m_idleNudgeToggle = new ToggleSwitch;
        addRow(cl, QStringLiteral("启用静止画面提醒"),
               QStringLiteral("只在专注计时进行中生效；暂停、分心警告或正在确认用途时不会触发。"),
               m_idleNudgeToggle, true);

        m_idleNudgeStepper = new NumberStepper;
        m_idleNudgeStepper->setRange(1, 30);
        m_idleNudgeStepper->setSingleStep(1);
        m_idleNudgeStepper->setSuffix(QStringLiteral(" 分钟"));
        addRow(cl, QStringLiteral("静止多久后提醒"),
               QStringLiteral("窗口与标题保持不变、且键盘鼠标都没有操作达到该时长时提醒一次；之后每隔同样时长最多再提醒一次，任何一次操作或切换窗口都会重新计时。"),
               m_idleNudgeStepper, false);
        lay->addWidget(card);
    }

    // ---------- 系统与托盘 ----------
    {
        auto cardPair = makeCard(QStringLiteral("系统与托盘"), QStringLiteral("控制开机启动与窗口最小化后的驻留方式。"));
        QFrame *card = cardPair.first;
        QVBoxLayout *cl = cardPair.second;
        m_autoStartToggle = new ToggleSwitch;
        addRow(cl, QStringLiteral("开机自动启动"),
               QStringLiteral("登录 Windows 后自动在系统托盘运行（写入当前用户的启动项，不需要管理员权限）。"),
               m_autoStartToggle, true);

        m_minimizeToggle = new ToggleSwitch;
        addRow(cl, QStringLiteral("最小化到系统托盘"),
               QStringLiteral("点击最小化按钮时隐藏窗口，不在任务栏占位；专注计时与守护继续进行。"),
               m_minimizeToggle, true);

        m_closeToggle = new ToggleSwitch;
        addRow(cl, QStringLiteral("关闭窗口时最小化到托盘"),
               QStringLiteral("点击右上角关闭按钮时不退出程序，而是留在托盘继续计时。"),
               m_closeToggle, false);
        lay->addWidget(card);
    }

    // ---------- 数据与新手引导 ----------
    {
        auto cardPair = makeCard(QStringLiteral("数据与新手引导"), QStringLiteral("统计和设置固定保存在软件根目录的 data 文件夹内，不写入系统盘用户目录，也不支持更换位置；删除 data 即可完全清空。"));
        QFrame *card = cardPair.first;
        QVBoxLayout *cl = cardPair.second;
        m_guideResetBtn = new QPushButton(QStringLiteral("重新显示"));
        m_guideResetBtn->setObjectName(QStringLiteral("outlineBtn"));
        m_guideResetBtn->setFixedHeight(36);
        m_guideResetBtn->setMinimumWidth(108);
        m_guideResetBtn->setCursor(Qt::PointingHandCursor);
        addRow(cl, QStringLiteral("用途命名新手引导"),
               QStringLiteral("重新显示指向用途输入框的虚线箭头和小标签。"),
               m_guideResetBtn, true);

        m_openDataBtn = new QPushButton(QStringLiteral("打开文件夹"));
        m_openDataBtn->setObjectName(QStringLiteral("outlineBtn"));
        m_openDataBtn->setFixedHeight(36);
        m_openDataBtn->setMinimumWidth(112);
        m_openDataBtn->setCursor(Qt::PointingHandCursor);
        m_dataPathLabel = makeLabel(QDir::toNativeSeparators(m_storage.dataDir()), QStringLiteral("settingDesc"));
        m_dataPathLabel->setWordWrap(true);
        m_dataPathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

        auto *row = new QWidget;
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 3, 0, 3);
        rl->setSpacing(16);
        auto *left = new QVBoxLayout;
        left->setContentsMargins(0, 0, 0, 0);
        left->setSpacing(3);
        left->addWidget(makeLabel(QStringLiteral("本地数据目录（固定在软件根目录）"), QStringLiteral("settingTitle")));
        left->addWidget(m_dataPathLabel);
        auto *lw = new QWidget(row);
        lw->setLayout(left);
        lw->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        rl->addWidget(lw, 1);
        rl->addWidget(m_openDataBtn, 0, Qt::AlignVCenter);
        cl->addWidget(row);
        cl->addWidget(makeHLine());
        auto *foot = makeLabel(QStringLiteral("番茄专注 v1.2.0 · 本地离线运行 · 不联网、不上传、不需要账号"), QStringLiteral("tinyHint"));
        foot->setAlignment(Qt::AlignCenter);
        cl->addWidget(foot);
        lay->addWidget(card);
    }

    lay->addStretch(1);
    scroll->setWidget(content);
    return scroll;
}

/* ========================================================================== */
/* 托盘与信号                                                                 */
/* ========================================================================== */

void MainWindow::buildTray()
{
    m_tray = new QSystemTrayIcon(Theme::appIcon(), this);
    m_tray->setToolTip(QStringLiteral("番茄专注"));
    m_trayMenu = new QMenu(this);
    m_actShow = m_trayMenu->addAction(QStringLiteral("打开主界面"));
    m_trayMenu->addSeparator();
    m_actToggle = m_trayMenu->addAction(QStringLiteral("开始专注"));
    m_actEnd = m_trayMenu->addAction(QStringLiteral("结束本轮"));
    m_actEnd->setEnabled(false);
    m_trayMenu->addSeparator();
    QAction *quitAct = m_trayMenu->addAction(QStringLiteral("退出番茄专注"));
    m_tray->setContextMenu(m_trayMenu);

    connect(m_actShow, &QAction::triggered, this, &MainWindow::restoreFromTray);
    connect(m_actToggle, &QAction::triggered, this, [this]() { onPrimaryClicked(); });
    connect(m_actEnd, &QAction::triggered, this, [this]() {
        restoreFromTray();
        requestEndSession();
    });
    connect(quitAct, &QAction::triggered, this, &MainWindow::requestQuit);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            if (isVisible() && !isMinimized())
                hideToTray(false);
            else
                restoreFromTray();
        }
    });
    m_tray->show();
}

void MainWindow::connectSignals()
{
    connect(m_purposeEdit, &QLineEdit::textEdited, this, [this](const QString &) { onPurposeEdited(); });
    connect(m_purposeEdit, &QLineEdit::editingFinished, this, [this]() {
        const QString norm = Model::normalizeTaskName(m_purposeEdit->text());
        if (m_purposeEdit->text() != norm)
            m_purposeEdit->setText(norm);
        onPurposeEdited();
    });
    connect(m_primaryBtn, &QPushButton::clicked, this, &MainWindow::onPrimaryClicked);
    connect(m_endBtn, &QPushButton::clicked, this, &MainWindow::requestEndSession);

    connect(m_prevBtn, &QPushButton::clicked, this, [this]() {
        if (m_statsRange == 0)
            m_cursorDate = m_cursorDate.addDays(-1);
        else if (m_statsRange == 1)
            m_cursorDate = m_cursorDate.addDays(-7);
        else
            m_cursorDate = m_cursorDate.addMonths(-1);
        refreshStats();
    });
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        if (m_statsRange == 0)
            m_cursorDate = m_cursorDate.addDays(1);
        else if (m_statsRange == 1)
            m_cursorDate = m_cursorDate.addDays(7);
        else
            m_cursorDate = m_cursorDate.addMonths(1);
        refreshStats();
    });
    connect(m_todayBtn, &QPushButton::clicked, this, [this]() {
        m_cursorDate = QDate::currentDate();
        refreshStats();
    });

    connect(m_focusStepper, &NumberStepper::valueChanged, this, &MainWindow::onFocusDefaultChanged);
    connect(m_warnStepper, &NumberStepper::valueChanged, this, &MainWindow::onWarnMinutesChanged);
    connect(m_guardToggle, &ToggleSwitch::toggled, this, &MainWindow::onGuardToggled);
    connect(m_soundToggle, &ToggleSwitch::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_settings.soundEnabled = on;
        m_storage.saveSettings(m_settings);
        if (m_soundStyleBtn)
            m_soundStyleBtn->setEnabled(on);
        if (m_soundPreviewBtn)
            m_soundPreviewBtn->setEnabled(on);
        if (!on)
            Sound::stop();
    });
    connect(m_soundStyleBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        menu.setObjectName(QStringLiteral("styleMenu"));
        for (const QString &id : Sound::styleIds()) {
            const bool cur = (id == m_settings.soundStyle);
            const QString label = Sound::styleLabel(id);
            QAction *act = menu.addAction(cur ? QStringLiteral("✓  %1").arg(label) : QStringLiteral("　　%1").arg(label));
            act->setData(id);
        }
        menu.setToolTipsVisible(true);
        const QPoint below = m_soundStyleBtn->mapToGlobal(QPoint(0, m_soundStyleBtn->height() + 4));
        QAction *chosen = menu.exec(QPoint(below.x(), below.y()));
        if (!chosen)
            return;
        applySoundStyle(chosen->data().toString(), true);
    });
    connect(m_soundPreviewBtn, &QPushButton::clicked, this, [this]() {
        Sound::preview(m_settings.soundStyle);
    });
    connect(m_idleNudgeToggle, &ToggleSwitch::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_settings.idleNudgeEnabled = on;
        m_storage.saveSettings(m_settings);
        if (m_idleNudgeStepper)
            m_idleNudgeStepper->setEnabled(on);
        resetStillTracking();
    });
    connect(m_idleNudgeStepper, &NumberStepper::valueChanged, this, [this](int v) {
        if (m_loading) return;
        m_settings.idleNudgeMinutes = qBound(1, v, 30);
        m_storage.saveSettings(m_settings);
        resetStillTracking();
    });
    connect(m_minimizeToggle, &ToggleSwitch::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_settings.minimizeToTray = on;
        m_storage.saveSettings(m_settings);
    });
    connect(m_closeToggle, &ToggleSwitch::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_settings.closeToTray = on;
        m_storage.saveSettings(m_settings);
    });
    connect(m_autoStartToggle, &ToggleSwitch::toggled, this, [this](bool on) {
        if (m_loading) return;
        if (!writeAutoStart(on)) {
            QMessageBox box(QMessageBox::Warning, QStringLiteral("番茄专注"),
                            QStringLiteral("写入开机启动项失败，请检查当前用户的启动项权限。"),
                            QMessageBox::Ok, this);
            box.exec();
            m_loading = true;
            m_autoStartToggle->setCheckedInstant(isAutoStartEnabled());
            m_loading = false;
        }
    });
    connect(m_rulesBtn, &QPushButton::clicked, this, &MainWindow::editRules);
    connect(m_guideResetBtn, &QPushButton::clicked, this, &MainWindow::resetGuide);
    connect(m_openDataBtn, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_storage.dataDir()));
    });
}

/* ========================================================================== */
/* 辅助：页面导航与整体刷新                                                   */
/* ========================================================================== */

void MainWindow::showPage(int index)
{
    if (index < 0 || index > 2)
        return;
    m_stack->setCurrentIndex(index);
    for (int i = 0; i < 3; ++i)
        m_nav[i]->setChecked(i == index);
    static const QString titles[3] = {QStringLiteral("专注计时"), QStringLiteral("数据统计"), QStringLiteral("偏好设置")};
    static const QString subs[3] = {
        QStringLiteral("给这段时间一个名字，然后心无旁骛地开始"),
        QStringLiteral("按日、周、月回看你的专注投入与用途分布"),
        QStringLiteral("计时、离线守护、托盘与本地数据")
    };
    m_pageTitle->setText(titles[index]);
    m_pageSubtitle->setText(subs[index]);
    if (m_guide && m_guide->isVisible())
        m_guide->hide();
    if (index == 1)
        refreshStats();
    else if (index == 2)
        refreshSettingsUi();
    else
        QTimer::singleShot(80, this, &MainWindow::showGuideIfNeeded);
}

void MainWindow::refreshAll()
{
    m_uiDate = QDate::currentDate();
    refreshHeaderPills();
    refreshSidebarToday();
    refreshTodayOverview();
    refreshRecent();
    refreshDurationChips();
    refreshRing();
    if (m_state == TimerState::Idle || m_state == TimerState::Paused || !m_hasSample || !m_settings.guardEnabled)
        refreshGuardIdle();
    else
        refreshGuardPolicyUi();
    refreshRulesSummary();
    if (m_stack->currentIndex() == 1)
        refreshStats();
    if (m_stack->currentIndex() == 2)
        refreshSettingsUi();
    updatePrimaryButton();
    updateInputLock();
    updateTrayState();
}

void MainWindow::refreshHeaderPills()
{
    setPill(m_headerDate, Model::formatHeaderDate(QDate::currentDate()), QStringLiteral("#FFFCF8"),
            QStringLiteral("#7A695E"), 32, 12, 14, QStringLiteral("#E8DCD0"));
    if (m_state == TimerState::Idle) {
        if (m_settings.guardEnabled)
            setPill(m_headerGuard, QStringLiteral("守护已就绪"), QStringLiteral("#F1E9DE"), QStringLiteral("#7E6D62"), 32, 12, 14);
        else
            setPill(m_headerGuard, QStringLiteral("守护已关闭"), QStringLiteral("#F1E9DE"), QStringLiteral("#8A7A70"), 32, 12, 14);
    } else if (m_state == TimerState::Paused) {
        setPill(m_headerGuard, QStringLiteral("专注已暂停"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 32, 12, 14);
    } else if (m_enforcing) {
        setPill(m_headerGuard, QStringLiteral("正在关闭干扰"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 32, 12, 14);
    } else if (m_guardWarning) {
        setPill(m_headerGuard, QStringLiteral("分心警告中"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 32, 12, 14);
    } else if (m_settings.guardEnabled) {
        setPill(m_headerGuard, QStringLiteral("守护进行中"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 32, 12, 14);
    } else {
        setPill(m_headerGuard, QStringLiteral("专注进行中"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 32, 12, 14);
    }
    if (m_overviewDate)
        m_overviewDate->setText(Model::formatHeaderDate(QDate::currentDate()));
}

void MainWindow::refreshSidebarToday()
{
    const QDate today = QDate::currentDate();
    int totalSec = 0;
    for (const SessionRecord &r : m_sessions) {
        if (r.start.date() == today)
            totalSec += r.seconds;
    }
    if (m_sideToday)
        m_sideToday->setText(Model::formatOverviewMinutes(totalSec));
}

void MainWindow::refreshTodayOverview()
{
    const QDate today = QDate::currentDate();
    int totalSec = 0;
    int distractSec = 0;
    int completed = 0;
    for (const SessionRecord &r : m_sessions) {
        if (r.start.date() != today)
            continue;
        totalSec += r.seconds;
        distractSec += r.distractSeconds;
        if (r.completed)
            ++completed;
    }
    m_overviewMinutes->setText(Model::formatOverviewMinutes(totalSec));
    m_overviewTomatoes->setText(QStringLiteral("%1 个").arg(completed));
    m_overviewDistract->setText(Model::formatDistraction(distractSec));
}

void MainWindow::refreshRecent()
{
    clearLayout(m_recentLayout);
    const QDate today = QDate::currentDate();
    QVector<SessionRecord> list;
    for (const SessionRecord &r : m_sessions) {
        if (r.start.date() == today)
            list.append(r);
    }
    std::sort(list.begin(), list.end(), [](const SessionRecord &a, const SessionRecord &b) {
        return a.start > b.start;
    });
    m_recentCount->setText(list.isEmpty() ? QStringLiteral("今日") : QStringLiteral("今日 %1 条").arg(list.size()));
    if (list.isEmpty()) {
        m_recentLayout->addWidget(makeEmptyState(QStringLiteral("今天还没有专注记录"),
                                                 QStringLiteral("完成第一颗番茄后，会出现在这里"),
                                                 m_recentLayout->parentWidget()), 1);
        return;
    }

    const int count = qMin(4, list.size());
    for (int i = 0; i < count; ++i) {
        const SessionRecord &r = list.at(i);
        const QString color = Model::colorForTask(r.name).name();
        auto *row = new QWidget;
        row->setFixedHeight(46);
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 2, 0, 2);
        hl->setSpacing(9);
        auto *dot = new QLabel(row);
        dot->setFixedSize(12, 12);
        dot->setPixmap(Theme::dotPixmap(color, 12));
        auto *col = new QVBoxLayout;
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(0);
        auto *name = new ElidedLabel(row);
        name->setStyleSheet(QStringLiteral("font-size:13px; font-weight:600; color:#2F2724;"));
        name->setFullText(r.name);
        auto *meta = makeLabel(QStringLiteral("%1 · %2").arg(r.start.toString(QStringLiteral("HH:mm")),
                                                            r.completed ? QStringLiteral("完成") : QStringLiteral("提前结束")));
        meta->setStyleSheet(QStringLiteral("font-size:11px; color:#938378;"));
        col->addWidget(name);
        col->addWidget(meta);
        auto *dur = makeLabel(Model::formatDurationCn(r.seconds));
        dur->setStyleSheet(QStringLiteral("font-size:13px; font-weight:700; color:#3A2F2A;"));
        dur->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        hl->addWidget(dot, 0, Qt::AlignVCenter);
        hl->addLayout(col, 1);
        hl->addWidget(dur, 0, Qt::AlignVCenter);
        m_recentLayout->addWidget(row);
    }
    m_recentLayout->addStretch(1);
}

void MainWindow::refreshDurationChips()
{
    if (!m_durationLayout || !m_durationGroup)
        return;
    clearLayout(m_durationLayout);
    m_durationChips.clear();

    auto *prefix = makeLabel(QStringLiteral("专注时长"));
    prefix->setStyleSheet(QStringLiteral("font-size:12px; color:#8F7F74;"));
    m_durationLayout->addWidget(prefix);

    QList<int> values = {15, 25, 45, 60};
    const int def = qBound(1, m_settings.defaultFocusMin, 180);
    if (!values.contains(def))
        values << def;
    std::sort(values.begin(), values.end());

    for (int v : values) {
        auto *b = new QPushButton(QString::number(v));
        b->setObjectName(QStringLiteral("durationChip"));
        b->setCheckable(true);
        b->setFixedHeight(30);
        b->setMinimumWidth(48);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(QStringLiteral("%1 分钟").arg(v));
        m_durationGroup->addButton(b, v);
        m_durationLayout->addWidget(b);
        m_durationChips.append(b);
        b->setChecked(v == m_selectedDurationMin);
        connect(b, &QPushButton::clicked, this, [this, v]() { onDurationChipClicked(v); });
    }
    auto *suffix = makeLabel(QStringLiteral("分钟"));
    suffix->setStyleSheet(QStringLiteral("font-size:12px; color:#8F7F74;"));
    m_durationLayout->addWidget(suffix);
    updateInputLock();
}

QString MainWindow::currentIdleTaskName() const
{
    return Model::normalizeTaskName(m_purposeEdit ? m_purposeEdit->text() : QStringLiteral("学习"));
}

void MainWindow::refreshRing()
{
    if (!m_ring)
        return;
    RingPhase phase = RingPhase::Idle;
    if (m_state == TimerState::Running)
        phase = (m_guardWarning || m_enforcing) ? RingPhase::Warning : RingPhase::Running;
    else if (m_state == TimerState::Paused)
        phase = RingPhase::Paused;
    const QString name = (m_state == TimerState::Idle || m_sessionName.isEmpty()) ? currentIdleTaskName() : m_sessionName;
    m_ring->setData(m_remainingMs, m_totalMs, name, phase, m_settings.guardEnabled);
    updateTrayTooltip();
}

void MainWindow::refreshGuardIdle()
{
    if (!m_guardPill)
        return;
    if (m_state == TimerState::Paused) {
        setPill(m_guardPill, QStringLiteral("已暂停"), QStringLiteral("#F1E9DE"), QStringLiteral("#7E6D62"), 24, 11, 10);
        m_guardDot->setPixmap(Theme::dotPixmap(QStringLiteral("#B8A99E"), 12));
        m_guardWindow->setFullText(QStringLiteral("专注已暂停，守护暂时停止"));
        m_guardDecision->hide();
        m_guardReason->setFullText(QStringLiteral("继续专注后会重新检测前台内容"));
    } else if (m_state == TimerState::Idle) {
        setPill(m_guardPill, QStringLiteral("待命中"), QStringLiteral("#F1E9DE"), QStringLiteral("#7E6D62"), 24, 11, 10);
        m_guardDot->setPixmap(Theme::dotPixmap(QStringLiteral("#B8A99E"), 12));
        m_guardWindow->setFullText(QStringLiteral("开始专注后自动检测前台内容"));
        m_guardDecision->hide();
        m_guardReason->setFullText(m_settings.guardEnabled ? QStringLiteral("离线判定 · 不联网 · 不上传数据")
                                                           : QStringLiteral("分心守护已在设置中关闭"));
    } else if (!m_hasSample) {
        if (m_settings.guardEnabled) {
            setPill(m_guardPill, QStringLiteral("识别中"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
            m_guardDot->setPixmap(Theme::dotPixmap(QStringLiteral("#C89A4A"), 12));
            m_guardWindow->setFullText(QStringLiteral("正在识别当前前台内容…"));
            m_guardDecision->hide();
            m_guardReason->setFullText(QStringLiteral("守护已开启，等待第一次采样"));
        } else {
            setPill(m_guardPill, QStringLiteral("守护关闭"), QStringLiteral("#F1E9DE"), QStringLiteral("#8A7A70"), 24, 11, 10);
            m_guardDot->setPixmap(Theme::dotPixmap(QStringLiteral("#B8A99E"), 12));
            m_guardWindow->setFullText(QStringLiteral("专注中，分心守护已关闭"));
            m_guardDecision->hide();
            m_guardReason->setFullText(QStringLiteral("仅保留倒计时与统计"));
        }
    }
    refreshGuardPolicyUi();
}

void MainWindow::refreshGuardPolicyUi()
{
    if (!m_budgetBar)
        return;
    const qint64 limitMs = qint64(qBound(1, m_settings.warnMinutes, 30)) * 60000;
    const qint64 remMs = qMax<qint64>(0, limitMs - m_distractAccumMs);
    const qint64 shownRem = m_budgetExhausted ? 0 : remMs;
    m_budgetLabel->setText(QStringLiteral("剩余 %1 / %2").arg(Model::formatClock(shownRem), Model::formatClock(limitMs)));
    const int value = qBound(0, int(qRound(1000.0 * double(shownRem) / double(limitMs))), 1000);
    m_budgetBar->setValue(value);

    QString chunk = QStringLiteral("#E55743");
    if (!m_settings.guardEnabled && m_state == TimerState::Idle)
        chunk = QStringLiteral("#CDB9A9");
    else if (m_guardWarning || m_enforcing || m_budgetExhausted)
        chunk = QStringLiteral("#D93A2B");
    m_budgetBar->setStyleSheet(QStringLiteral(
        "QProgressBar#budgetBar { background:#EFE4D8; border:none; border-radius:4px; } "
        "QProgressBar#budgetBar::chunk { background:%1; border-radius:4px; }").arg(chunk));

    QString hint;
    if (!m_settings.guardEnabled)
        hint = QStringLiteral("分心守护已关闭，仅保留倒计时与统计。");
    else if (m_enforcing)
        hint = QStringLiteral("正在关闭当前干扰内容，请稍候…");
    else if (m_state == TimerState::Idle || m_state == TimerState::Paused)
        hint = QStringLiteral("离开学习内容时暂停主倒计时；累计达到阈值后自动关闭干扰页面。");
    else if (m_budgetExhausted)
        hint = QStringLiteral("本轮分心额度已用完，再次分心将直接关闭干扰内容。");
    else if (m_askKind == AskKind::Ambiguous)
        hint = QStringLiteral("右下角等你确认：该页面是否与当前用途有关；主倒计时继续。");
    else if (m_askKind == AskKind::Switch)
        hint = QStringLiteral("右下角等你确认：是否切换本轮用途；主倒计时继续。");
    else if (m_guardWarning)
        hint = QStringLiteral("倒计时结束后自动关闭干扰页面；关掉它即恢复主倒计时。");
    else
        hint = QStringLiteral("离开学习内容时暂停主倒计时；累计达到阈值后自动关闭干扰页面。");
    m_budgetHint->setText(hint);
}

void MainWindow::refreshRulesSummary()
{
    if (!m_rulesSummary)
        return;
    m_rulesSummary->setText(QStringLiteral("当前：信任 %1 项 · 屏蔽 %2 项")
                                .arg(m_settings.trustedRules.size())
                                .arg(m_settings.blockedRules.size()));
    if (m_rulesBtn) {
        QStringList tip;
        tip << QStringLiteral("信任：") + (m_settings.trustedRules.isEmpty() ? QStringLiteral("（无）") : m_settings.trustedRules.join(QStringLiteral("、")));
        tip << QStringLiteral("屏蔽：") + (m_settings.blockedRules.isEmpty() ? QStringLiteral("（无）") : m_settings.blockedRules.join(QStringLiteral("、")));
        m_rulesBtn->setToolTip(tip.join(QLatin1Char('\n')));
    }
}

void MainWindow::applySoundStyle(const QString &styleId, bool withPreview)
{
    m_settings.soundStyle = Sound::normalizeStyle(styleId);
    if (m_soundStyleBtn) {
        m_soundStyleBtn->setText(Sound::styleLabel(m_settings.soundStyle) + QStringLiteral("  ▾"));
        m_soundStyleBtn->setToolTip(Sound::styleDesc(m_settings.soundStyle));
    }
    m_storage.saveSettings(m_settings);
    if (withPreview && m_settings.soundEnabled)
        Sound::preview(m_settings.soundStyle);
}

void MainWindow::refreshSettingsUi()
{
    if (!m_focusStepper)
        return;
    m_loading = true;
    m_focusStepper->setValue(qBound(1, m_settings.defaultFocusMin, 180));
    m_warnStepper->setValue(qBound(1, m_settings.warnMinutes, 30));
    m_guardToggle->setCheckedInstant(m_settings.guardEnabled);
    m_soundToggle->setCheckedInstant(m_settings.soundEnabled);
    if (m_soundStyleBtn) {
        m_settings.soundStyle = Sound::normalizeStyle(m_settings.soundStyle);
        m_soundStyleBtn->setText(Sound::styleLabel(m_settings.soundStyle) + QStringLiteral("  ▾"));
        m_soundStyleBtn->setToolTip(Sound::styleDesc(m_settings.soundStyle));
        m_soundStyleBtn->setEnabled(m_settings.soundEnabled);
        m_soundPreviewBtn->setEnabled(m_settings.soundEnabled);
    }
    if (m_idleNudgeToggle) {
        m_idleNudgeToggle->setCheckedInstant(m_settings.idleNudgeEnabled);
        m_idleNudgeStepper->setValue(qBound(1, m_settings.idleNudgeMinutes, 30));
        m_idleNudgeStepper->setEnabled(m_settings.idleNudgeEnabled);
    }
    m_minimizeToggle->setCheckedInstant(m_settings.minimizeToTray);
    m_closeToggle->setCheckedInstant(m_settings.closeToTray);
    m_autoStartToggle->setCheckedInstant(isAutoStartEnabled());
    if (m_dataPathLabel)
        m_dataPathLabel->setText(QDir::toNativeSeparators(m_storage.dataDir()));
    m_loading = false;
    refreshRulesSummary();
}

void MainWindow::updateInputLock()
{
    const bool locked = (m_state != TimerState::Idle);
    if (m_purposeEdit)
        m_purposeEdit->setEnabled(!locked);
    for (QPushButton *b : m_presetChips)
        b->setEnabled(!locked);
    for (QPushButton *b : m_durationChips)
        b->setEnabled(!locked);
    if (m_endBtn)
        m_endBtn->setEnabled(locked);
}

void MainWindow::updatePrimaryButton()
{
    if (!m_primaryBtn)
        return;
    if (m_state == TimerState::Idle)
        m_primaryBtn->setText(QStringLiteral("开始专注"));
    else if (m_state == TimerState::Running)
        m_primaryBtn->setText(QStringLiteral("暂停专注"));
    else
        m_primaryBtn->setText(QStringLiteral("继续专注"));
}

void MainWindow::updateTrayState()
{
    if (!m_actToggle)
        return;
    if (m_state == TimerState::Idle) {
        m_actToggle->setText(QStringLiteral("开始专注"));
        m_actEnd->setEnabled(false);
    } else if (m_state == TimerState::Running) {
        m_actToggle->setText(QStringLiteral("暂停专注"));
        m_actEnd->setEnabled(true);
    } else {
        m_actToggle->setText(QStringLiteral("继续专注"));
        m_actEnd->setEnabled(true);
    }
    updateTrayTooltip();
}

void MainWindow::updateTrayTooltip()
{
    if (!m_tray)
        return;
    if (m_state == TimerState::Idle) {
        m_tray->setToolTip(QStringLiteral("番茄专注 · 准备就绪"));
        return;
    }
    QString text = QStringLiteral("番茄专注 · %1 · %2").arg(m_sessionName, Model::formatClock(m_remainingMs));
    if (m_enforcing)
        text = QStringLiteral("番茄专注 · %1 · 正在关闭干扰").arg(m_sessionName);
    else if (m_guardWarning) {
        const qint64 limitMs = qint64(m_settings.warnMinutes) * 60000;
        const qint64 rem = qMax<qint64>(0, limitMs - m_distractAccumMs);
        text = QStringLiteral("番茄专注 · %1 · 分心警告 %2").arg(m_sessionName, Model::formatClock(rem));
    } else if (m_askKind != AskKind::None) {
        text = QStringLiteral("番茄专注 · %1 · 待确认").arg(m_sessionName);
    } else if (m_state == TimerState::Paused) {
        text = QStringLiteral("番茄专注 · %1 · 已暂停 %2").arg(m_sessionName, Model::formatClock(m_remainingMs));
    }
    m_tray->setToolTip(text);
}

/* ========================================================================== */
/* 专注会话                                                                   */
/* ========================================================================== */

void MainWindow::onPurposeEdited()
{
    const QString text = m_purposeEdit->text();
    const QString preview = text.trimmed().isEmpty() ? QStringLiteral("学习") : text.trimmed();
    const QColor color = Model::colorForTask(preview);
    if (m_purposeColorAction)
        m_purposeColorAction->setIcon(Theme::dotPixmap(color.name(), 16));

    const bool exclusive = m_presetGroup->exclusive();
    m_presetGroup->setExclusive(false);
    for (QPushButton *b : m_presetChips)
        b->setChecked(b->text() == preview);
    m_presetGroup->setExclusive(exclusive);

    if (m_state == TimerState::Idle)
        refreshRing();
}

void MainWindow::applyPreset(const QString &name)
{
    if (m_state != TimerState::Idle)
        return;
    if (m_purposeEdit->text() != name)
        m_purposeEdit->setText(name);
    onPurposeEdited();
}

void MainWindow::onDurationChipClicked(int minutes)
{
    if (m_state != TimerState::Idle)
        return;
    const int oldDefault = m_settings.defaultFocusMin;
    m_selectedDurationMin = qBound(1, minutes, 180);
    m_settings.defaultFocusMin = m_selectedDurationMin;
    m_totalMs = qint64(m_selectedDurationMin) * 60000;
    m_remainingMs = m_totalMs;
    m_storage.saveSettings(m_settings);

    m_loading = true;
    m_focusStepper->setValue(m_selectedDurationMin);
    m_loading = false;

    const QList<int> standard = {15, 25, 45, 60};
    const bool defaultSetChanged = (oldDefault != m_settings.defaultFocusMin)
        && (!standard.contains(oldDefault) || !standard.contains(m_settings.defaultFocusMin));
    if (defaultSetChanged) {
        QTimer::singleShot(0, this, &MainWindow::refreshDurationChips);
    } else {
        for (QPushButton *b : m_durationChips) {
            if (b->text() == QString::number(minutes))
                b->setChecked(true);
        }
    }
    refreshRing();
    updateTrayState();
}

void MainWindow::onFocusDefaultChanged(int minutes)
{
    if (m_loading)
        return;
    m_settings.defaultFocusMin = qBound(1, minutes, 180);
    m_storage.saveSettings(m_settings);
    m_selectedDurationMin = m_settings.defaultFocusMin;
    if (m_state == TimerState::Idle) {
        m_totalMs = qint64(m_selectedDurationMin) * 60000;
        m_remainingMs = m_totalMs;
        refreshDurationChips();
        refreshRing();
        updateTrayTooltip();
    }
}

void MainWindow::onWarnMinutesChanged(int minutes)
{
    if (m_loading)
        return;
    m_settings.warnMinutes = qBound(1, minutes, 30);
    m_storage.saveSettings(m_settings);
    const qint64 limitMs = qint64(m_settings.warnMinutes) * 60000;
    if (m_state == TimerState::Running) {
        if (m_distractAccumMs >= limitMs && !m_budgetExhausted)
            m_budgetExhausted = true;
        m_guard->updatePolicy(m_sessionToken, m_sessionName, m_settings);
        if (m_guardWarning)
            m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    }
    refreshGuardPolicyUi();
    updateTrayTooltip();
}

void MainWindow::onGuardToggled(bool on)
{
    if (m_loading)
        return;
    m_settings.guardEnabled = on;
    m_storage.saveSettings(m_settings);
    if (m_state == TimerState::Running) {
        if (on) {
            startGuardForSession();
            refreshGuardIdle();
            refreshRing();
        } else {
            if (m_guardWarning || (m_popup && m_popup->isVisible()))
                clearWarningWithoutUi();
            clearAskPopup();
            stopGuard();
            m_enforcing = false;
            m_hasSample = false;
            refreshGuardIdle();
            refreshRing();
        }
    } else {
        refreshGuardIdle();
        refreshRing();
    }
    refreshHeaderPills();
    updateTrayTooltip();
}

bool MainWindow::confirmDialog(const QString &title, const QString &text, const QString &acceptText,
                               const QString &rejectText)
{
    QMessageBox box(this);
    box.setWindowTitle(title);
    box.setText(text);
    box.setIcon(QMessageBox::NoIcon);
    QPushButton *accept = box.addButton(acceptText, QMessageBox::AcceptRole);
    QPushButton *reject = box.addButton(rejectText, QMessageBox::RejectRole);
    box.setDefaultButton(reject);
    box.setEscapeButton(reject);
    box.exec();
    return box.clickedButton() == accept;
}

void MainWindow::onPrimaryClicked()
{
    if (m_state == TimerState::Idle) {
        if (isHidden() || isMinimized())
            restoreFromTray();
        startSession();
    } else if (m_state == TimerState::Running) {
        pauseSession();
    } else {
        resumeSession();
    }
}

void MainWindow::startSession()
{
    if (m_state != TimerState::Idle)
        return;
    const QString name = currentIdleTaskName();
    m_purposeEdit->setText(name);
    onPurposeEdited();

    m_sessionName = name;
    m_totalMs = qint64(m_selectedDurationMin) * 60000;
    m_remainingMs = m_totalMs;
    m_distractAccumMs = 0;
    m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    m_sessionStart = QDateTime::currentDateTime();
    m_guardWarning = false;
    m_enforcing = false;
    m_budgetExhausted = false;
    m_postEnforceLock = false;
    m_pendingDistractCount = 0;
    m_pendingTarget = GuardTarget{};
    m_warningTarget = GuardTarget{};
    m_enforcedTarget = GuardTarget{};
    m_postTrustCooldownUntilMs = 0;
    m_warningShowCount = 0;
    m_hasSample = false;
    m_lastSample = GuardSample{};
    m_askKind = AskKind::None;
    m_askSample = GuardSample{};
    m_askCountdownSec = 0;
    m_othersugTarget = GuardTarget{};
    m_othersugStreak = 0;
    m_ambiguousTarget = GuardTarget{};
    m_ambiguousStreak = 0;
    if (m_askPopup)
        m_askPopup->hide();
    m_state = TimerState::Running;

    if (m_guide && m_guide->isVisible()) {
        m_guide->hide();
        if (!m_settings.guideSeen) {
            m_settings.guideSeen = true;
            m_storage.saveSettings(m_settings);
        }
    }

    m_tickTimer->start();
    resetStillTracking();
    if (m_idleTimer)
        m_idleTimer->start();
    updateInputLock();
    updatePrimaryButton();
    refreshRing();
    m_guardDecision->hide();
    if (m_settings.guardEnabled)
        startGuardForSession();
    refreshGuardIdle();
    refreshHeaderPills();
    updateTrayState();
}

void MainWindow::pauseSession()
{
    if (m_state != TimerState::Running)
        return;
    if (m_guardWarning || (m_popup && m_popup->isVisible()))
        clearWarningWithoutUi();
    clearAskPopup();
    m_state = TimerState::Paused;
    m_enforcing = false;
    m_pendingDistractCount = 0;
    m_tickTimer->stop();
    if (m_idleTimer)
        m_idleTimer->stop();
    resetStillTracking();
    if (m_toast)
        m_toast->dismiss();
    stopGuard();
    updatePrimaryButton();
    refreshRing();
    refreshGuardIdle();
    refreshHeaderPills();
    updateTrayState();
}

void MainWindow::resumeSession()
{
    if (m_state != TimerState::Paused)
        return;
    m_state = TimerState::Running;
    m_guardWarning = false;
    m_enforcing = false;
    m_pendingDistractCount = 0;
    m_hasSample = false;
    m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    m_tickTimer->start();
    resetStillTracking();
    if (m_idleTimer)
        m_idleTimer->start();
    if (m_settings.guardEnabled)
        startGuardForSession();
    updatePrimaryButton();
    refreshRing();
    refreshGuardIdle();
    refreshHeaderPills();
    updateTrayState();
}

void MainWindow::requestEndSession()
{
    if (m_state == TimerState::Idle)
        return;
    const int focusedSec = int(qMax<qint64>(0, m_totalMs - m_remainingMs) / 1000);
    QString text;
    if (focusedSec >= 60)
        text = QStringLiteral("结束本轮专注？\n已专注约 %1 分钟，将按实际时长计入统计。").arg(qMax(1, focusedSec / 60));
    else
        text = QStringLiteral("结束本轮专注？\n本轮专注不足 1 分钟，不会计入统计。");
    if (!confirmDialog(QStringLiteral("结束本轮"), text, QStringLiteral("结束本轮"), QStringLiteral("继续专注")))
        return;
    finishSession(false);
    resetToIdle();
}

void MainWindow::completeSession()
{
    const QString completedName = m_sessionName;
    const qint64 completedMs = m_totalMs;
    finishSession(true);
    resetToIdle();
    if (m_settings.soundEnabled)
        Sound::playFinish(m_settings.soundStyle);
    if (m_toast) {
        m_toast->showToast(QStringLiteral("番茄专注 · 本轮完成"),
                           QStringLiteral("本次番茄已结束"),
                           QStringLiteral("「%1」· %2 专注完成，做得漂亮！起来伸个懒腰、喝口水，休息一下再开始下一轮。")
                               .arg(completedName, Model::formatDurationCn(int(completedMs / 1000))),
                           QStringLiteral("#E55743"), QStringLiteral("✓"), 7000);
    }
}

void MainWindow::finishSession(bool completed)
{
    const QDateTime now = QDateTime::currentDateTime();
    const int focusedSec = completed ? int(m_totalMs / 1000) : int(qMax<qint64>(0, m_totalMs - m_remainingMs) / 1000);
    if (!completed && focusedSec < 60)
        return;
    if (m_sessionName.trimmed().isEmpty())
        return;
    SessionRecord r;
    r.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    r.name = m_sessionName;
    r.start = m_sessionStart;
    r.end = now;
    r.seconds = qMax(1, focusedSec);
    r.distractSeconds = int(qMax<qint64>(0, m_distractAccumMs) / 1000);
    r.completed = completed;
    m_sessions.append(r);
    m_storage.saveSessions(m_sessions);
}

void MainWindow::resetToIdle()
{
    m_tickTimer->stop();
    if (m_idleTimer)
        m_idleTimer->stop();
    resetStillTracking();
    stopGuard();
    if (m_popup)
        m_popup->hide();
    clearAskPopup();
    m_state = TimerState::Idle;
    m_guardWarning = false;
    m_enforcing = false;
    m_budgetExhausted = false;
    m_postEnforceLock = false;
    m_pendingDistractCount = 0;
    m_distractAccumMs = 0;
    m_hasSample = false;
    m_sessionName.clear();
    m_lastTickMs = 0;
    m_selectedDurationMin = qBound(1, m_settings.defaultFocusMin, 180);
    m_totalMs = qint64(m_selectedDurationMin) * 60000;
    m_remainingMs = m_totalMs;

    updateInputLock();
    updatePrimaryButton();
    refreshDurationChips();
    refreshRing();
    refreshGuardIdle();
    refreshHeaderPills();
    refreshTodayOverview();
    refreshRecent();
    refreshSidebarToday();
    updateTrayState();
    if (m_stack->currentIndex() == 1)
        refreshStats();
}

void MainWindow::startGuardForSession()
{
    if (!m_settings.guardEnabled)
        return;
    const quint64 token = ++m_guardCounter;
    m_sessionToken = token;
    m_hasSample = false;
    m_lastSample = GuardSample{};
    m_pendingDistractCount = 0;
    m_pendingTarget = GuardTarget{};
    clearAskPopup();
    m_guard->startSession(token, m_sessionName, m_settings);
}

void MainWindow::stopGuard()
{
    if (m_guard)
        m_guard->stopSession();
}

/* ========================================================================== */
/* 计时 tick 与守护状态机                                                     */
/* ========================================================================== */

void MainWindow::onTick()
{
    if (m_state != TimerState::Running)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 delta = qBound<qint64>(qint64(0), now - m_lastTickMs, qint64(3000));
    m_lastTickMs = now;
    if (delta <= 0)
        return;
    if (m_enforcing)
        return;

    if (m_guardWarning) {
        m_distractAccumMs += delta;
        const qint64 limitMs = qint64(m_settings.warnMinutes) * 60000;
        const qint64 remMs = qMax<qint64>(0, limitMs - m_distractAccumMs);
        if (m_popup && m_popup->isVisible())
            m_popup->setRemaining(remMs);
        refreshGuardPolicyUi();
        updateTrayTooltip();
        if (m_distractAccumMs >= limitMs)
            enforceNow();
        return;
    }

    // 待确认/建议切换：主倒计时继续走；停留超时未选择则按“无关/暂不”处理并进入分心警告。
    if (m_askKind != AskKind::None) {
        m_askCountdownSec = qMax(0, m_askCountdownSec - 1);
        if (m_askPopup)
            m_askPopup->setCountdown(m_askCountdownSec);
        if (m_askCountdownSec <= 0) {
            const GuardSample pending = m_askSample;
            clearAskPopup();
            if (m_state == TimerState::Running && pending.hwnd != 0) {
                m_guard->rejectCurrent(m_sessionToken);
                activateWarning(pending);
            }
            return;
        }
    }

    m_remainingMs = qMax<qint64>(0, m_remainingMs - delta);
    if (m_remainingMs <= 0) {
        m_remainingMs = 0;
        completeSession();
        return;
    }
    refreshRing();
}

/* ========================================================================== */
/* 静止画面提醒（专注射时长时间停留在同一画面且无键鼠输入）                    */
/* ========================================================================== */

void MainWindow::resetStillTracking()
{
    m_stillHwnd = 0;
    m_stillTitle.clear();
    m_stillSinceMs = 0;
    m_lastNudgeMs = 0;
    m_nudgeCount = 0;
}

void MainWindow::onIdleNudgeCheck()
{
    if (m_state != TimerState::Running || !m_settings.idleNudgeEnabled)
        return;
    // 分心警告 / 待确认弹窗 / 强制关闭进行中时，不叠加静止提醒。
    if (m_guardWarning || m_enforcing || m_askKind != AskKind::None || (m_popup && m_popup->isVisible())
        || (m_askPopup && m_askPopup->isVisible())) {
        resetStillTracking();
        return;
    }
#ifdef Q_OS_WIN
    const HWND fg = GetForegroundWindow();
    if (!fg) {
        resetStillTracking();
        return;
    }
    wchar_t titleBuf[512];
    const int len = GetWindowTextW(fg, titleBuf, 512);
    const QString title = QString::fromWCharArray(titleBuf, qMax(0, len)).trimmed();
    const QString proc = processBaseNameForWindow(fg);
    const QString selfProc = QFileInfo(QCoreApplication::applicationFilePath()).fileName().toLower();

    // 桌面 / 任务栏 / 开始菜单 / 锁屏 / 本软件自身 不算「停在某个应用画面」。
    static const QStringList kShellProcs = {
        QStringLiteral("explorer.exe"), QStringLiteral("searchhost.exe"), QStringLiteral("searchapp.exe"),
        QStringLiteral("startmenuexperiencehost.exe"), QStringLiteral("shellexperiencehost.exe"),
        QStringLiteral("lockapp.exe"), QStringLiteral("applicationframehost.exe"), QStringLiteral("textinputhost.exe"),
    };
    if (proc.isEmpty() || proc == selfProc || kShellProcs.contains(proc)) {
        resetStillTracking();
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const quintptr fgKey = reinterpret_cast<quintptr>(fg);
    if (m_stillHwnd != fgKey || m_stillTitle != title) {
        m_stillHwnd = fgKey;
        m_stillTitle = title;
        m_stillSinceMs = now;
        return; // 刚切到新画面，从下一个 2 秒周期开始累计
    }

    const qint64 thresholdMs = qint64(qBound(1, m_settings.idleNudgeMinutes, 30)) * 60000;
    const qint64 idleMs = inputIdleMilliseconds();
    qint64 stillMs = now - m_stillSinceMs;
    if (idleMs > 0)
        stillMs = qMin(stillMs, idleMs); // 只要动过键盘或鼠标，静止时长就按输入空闲时间重新算
    if (stillMs < thresholdMs)
        return;
    if (m_lastNudgeMs > 0 && now - m_lastNudgeMs < thresholdMs)
        return;

    m_lastNudgeMs = now;
    ++m_nudgeCount;
    showIdleNudge();
#endif
}

void MainWindow::showIdleNudge()
{
    const int mins = qBound(1, m_settings.idleNudgeMinutes, 30);
    const QString taskShort = Model::shortTaskName(m_sessionName, 8);
    const QString lines[] = {
        QStringLiteral("画面已经 %1 分钟没动过了——是不是拿起手机了？把手机放远一点，「%2」的倒计时还在等你。"),
        QStringLiteral("别让屏幕替你发呆。回来吧，「%2」这一轮还没结束，剩下的时间我们接着走。"),
        QStringLiteral("专注最怕的不是难题，而是顺手点开的那一下。深呼吸，回到「%2」，从下一分钟重新开始。"),
        QStringLiteral("你已经在这个画面停了 %1 分钟。伸个懒腰、喝口水，然后把注意力带回「%2」。"),
    };
    const QString body = lines[qAbs(m_nudgeCount - 1) % 4].arg(QString::number(mins), taskShort);
    if (m_toast) {
        m_toast->showToast(QStringLiteral("番茄专注 · 静止提醒"),
                           QStringLiteral("画面已经 %1 分钟没有变化").arg(mins), body,
                           QStringLiteral("#C98A1E"), QStringLiteral("醒"), 8000);
    }
    if (m_settings.soundEnabled)
        Sound::playNudge();
}

GuardTarget MainWindow::targetFromSample(const GuardSample &sample) const
{
    GuardTarget t;
    t.hwnd = sample.hwnd;
    t.pid = sample.pid;
    t.processName = sample.processName;
    t.windowTitle = sample.windowTitle;
    t.pageTitle = sample.pageTitle;
    t.host = sample.host;
    t.isBrowser = sample.isBrowser;
    t.category = sample.category;
    t.allowForceKill = (sample.category == QStringLiteral("app_game")
        || sample.category == QStringLiteral("app_video")
        || sample.category == QStringLiteral("app_social"));
    return t;
}

bool MainWindow::sameTarget(const GuardTarget &a, const GuardTarget &b)
{
    if (a.hwnd == 0 || b.hwnd == 0)
        return false;
    if (a.isBrowser && b.isBrowser)
        return a.hwnd == b.hwnd && a.processName == b.processName && a.pageTitle == b.pageTitle;
    return a.hwnd == b.hwnd && a.pid == b.pid && a.processName == b.processName;
}

void MainWindow::clearWarningWithoutUi()
{
    m_guardWarning = false;
    m_pendingDistractCount = 0;
    if (m_popup)
        m_popup->hide();
}

bool MainWindow::sameSampleTarget(const GuardSample &a, const GuardSample &b) const
{
    if (a.hwnd == 0 || b.hwnd == 0)
        return false;
    if (a.isBrowser && b.isBrowser)
        return a.hwnd == b.hwnd && a.processName == b.processName && a.pageTitle == b.pageTitle;
    return a.hwnd == b.hwnd && a.pid == b.pid && a.processName == b.processName;
}

void MainWindow::clearAskPopup()
{
    m_askKind = AskKind::None;
    m_askCountdownSec = 0;
    m_askSample = GuardSample{};
    if (m_askPopup)
        m_askPopup->hide();
    // 只有主动离开/取消时才清空连续计数；切换任务时也会调用，避免下一轮沿用旧候选。
    m_othersugTarget = GuardTarget{};
    m_othersugStreak = 0;
    m_ambiguousTarget = GuardTarget{};
    m_ambiguousStreak = 0;
    // 弹窗自动隐藏/取消后立即把守护卡提示文案恢复为普通状态，避免残留“等你确认”。
    refreshGuardPolicyUi();
    refreshRing();
    updateTrayTooltip();
}

void MainWindow::updateGuardSampleUi(const GuardSample &sample)
{
    m_guardWindow->setFullText(sample.foregroundLine());
    const QString color = Model::decisionColor(static_cast<int>(sample.decision));
    m_guardDecision->setText(Model::decisionLabel(static_cast<int>(sample.decision)));
    m_guardDecision->setStyleSheet(QStringLiteral("font-size:11px; font-weight:700; color:%1;").arg(color));
    m_guardDecision->show();
    m_guardReason->setFullText(sample.reason);
    m_guardDot->setPixmap(Theme::dotPixmap(color, 12));
}

void MainWindow::handleGuardSample(const GuardSample &sample)
{
    if (m_state != TimerState::Running || !m_settings.guardEnabled || sample.sessionId != m_sessionToken || m_enforcing)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (sample.decision == GuardDecision::Distract && now < m_postTrustCooldownUntilMs)
        return;

    m_lastSample = sample;
    m_hasSample = true;
    updateGuardSampleUi(sample);

    const bool isAsk = sample.decision == GuardDecision::Ambiguous || sample.decision == GuardDecision::OtherSubject;
    if (m_askKind != AskKind::None && !sameSampleTarget(sample, m_askSample))
        clearAskPopup();
    if (!isAsk) {
        m_othersugTarget = GuardTarget{};
        m_othersugStreak = 0;
        m_ambiguousTarget = GuardTarget{};
        m_ambiguousStreak = 0;
        if (m_askKind != AskKind::None)
            clearAskPopup();
    }

    if (sample.decision != GuardDecision::Distract
        && sample.decision != GuardDecision::Ambiguous
        && sample.decision != GuardDecision::OtherSubject) {
        m_pendingDistractCount = 0;
        if (m_guardWarning) {
#ifdef Q_OS_WIN
            // 点击右下角“无关/暂不”按钮时，不抢焦点的弹窗会让前台短暂变空；
            // 此时只要被警告的目标窗口仍然存在，就保持警告倒计时，等用户真正关闭/切走它。
            const bool blankForeground = sample.hwnd == 0 || sample.processName.isEmpty();
            if (blankForeground && m_warningTarget.hwnd != 0
                && IsWindow(reinterpret_cast<HWND>(static_cast<quintptr>(m_warningTarget.hwnd))))
                return;
#endif
            deactivateWarning(true);
        }
        if (m_postEnforceLock) {
            m_postEnforceLock = false;
            refreshGuardPolicyUi();
        }
        if (!m_guardWarning)
            setPill(m_guardPill, QStringLiteral("守护中"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 24, 11, 10);
        return;
    }

    if (sample.decision == GuardDecision::Ambiguous) {
        const GuardTarget t = targetFromSample(sample);
        if (m_guardWarning) {
            if (sameTarget(t, m_warningTarget))
                return;
            deactivateWarning(true);
        }
        if (m_postEnforceLock || m_budgetExhausted) {
            m_guard->rejectCurrent(m_sessionToken);
            setPill(m_guardPill, QStringLiteral("已达阈值"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 24, 11, 10);
            return;
        }
        if (m_askKind == AskKind::Ambiguous && sameSampleTarget(sample, m_askSample)) {
            m_askSample = sample;
            setPill(m_guardPill, QStringLiteral("待确认"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
            return;
        }
        if (m_askKind == AskKind::Switch)
            clearAskPopup();
        if (!sameTarget(t, m_ambiguousTarget)) {
            m_ambiguousTarget = t;
            m_ambiguousStreak = 1;
        } else {
            ++m_ambiguousStreak;
        }
        if (m_ambiguousStreak >= 2) {
            m_ambiguousStreak = 0;
            m_askKind = AskKind::Ambiguous;
            m_askSample = sample;
            m_askCountdownSec = 10;
            if (m_toast)
                m_toast->dismiss();
            if (m_askPopup) {
                m_askPopup->showAmbiguous(m_sessionName, sample.displayForPopup());
                m_askPopup->setCountdown(m_askCountdownSec);
            }
            if (m_settings.soundEnabled)
                Sound::playAsk();
            setPill(m_guardPill, QStringLiteral("待确认"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
            refreshRing();
            refreshGuardPolicyUi();
            refreshHeaderPills();
            updateTrayTooltip();
        } else {
            setPill(m_guardPill, QStringLiteral("观察中"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
        }
        return;
    }

    if (sample.decision == GuardDecision::OtherSubject) {
        const GuardTarget t = targetFromSample(sample);
        if (m_guardWarning) {
            if (sameTarget(t, m_warningTarget))
                return;
            deactivateWarning(true);
        }
        if (m_postEnforceLock || m_budgetExhausted) {
            m_guard->rejectCurrent(m_sessionToken);
            setPill(m_guardPill, QStringLiteral("已达阈值"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 24, 11, 10);
            return;
        }
        if (m_askKind == AskKind::Switch && sameSampleTarget(sample, m_askSample)) {
            m_askSample = sample;
            setPill(m_guardPill, QStringLiteral("待切换"), QStringLiteral("#F3ECFA"), QStringLiteral("#7A4BA8"), 24, 11, 10);
            return;
        }
        if (m_askKind == AskKind::Ambiguous)
            clearAskPopup();
        if (!sameTarget(t, m_othersugTarget)) {
            m_othersugTarget = t;
            m_othersugStreak = 1;
        } else {
            ++m_othersugStreak;
        }
        // 连续 4 次采样（至少跨 3 秒）才询问，避免“只是看一眼就切回”被打扰。
        if (m_othersugStreak >= 4) {
            m_othersugStreak = 0;
            m_askKind = AskKind::Switch;
            m_askSample = sample;
            m_askCountdownSec = 12;
            if (m_toast)
                m_toast->dismiss();
            if (m_askPopup) {
                m_askPopup->showSwitch(m_sessionName, sample.suggestedTask, sample.suggestedLabel, sample.displayForPopup());
                m_askPopup->setCountdown(m_askCountdownSec);
            }
            if (m_settings.soundEnabled)
                Sound::playAsk();
            setPill(m_guardPill, QStringLiteral("待切换"), QStringLiteral("#F3ECFA"), QStringLiteral("#7A4BA8"), 24, 11, 10);
            refreshRing();
            refreshGuardPolicyUi();
            refreshHeaderPills();
            updateTrayTooltip();
        } else {
            setPill(m_guardPill, QStringLiteral("观察中"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
        }
        return;
    }

    // 分心样本
    if (m_guardWarning) {
        m_pendingDistractCount = 0;
        return;
    }
    if (m_postEnforceLock) {
        setPill(m_guardPill, QStringLiteral("已达阈值"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 24, 11, 10);
        return;
    }

    const GuardTarget t = targetFromSample(sample);
    if (!sameTarget(t, m_pendingTarget)) {
        m_pendingTarget = t;
        m_pendingDistractCount = 1;
    } else {
        ++m_pendingDistractCount;
    }

    const qint64 limitMs = qint64(m_settings.warnMinutes) * 60000;
    if (m_distractAccumMs >= limitMs)
        m_budgetExhausted = true;

    if (m_budgetExhausted) {
        if (m_pendingDistractCount >= 2) {
            m_warningTarget = t;
            enforceNow();
        } else {
            setPill(m_guardPill, QStringLiteral("观察中"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
        }
        return;
    }

    if (m_pendingDistractCount >= 2) {
        activateWarning(sample);
    } else {
        setPill(m_guardPill, QStringLiteral("观察中"), QStringLiteral("#F7EDD9"), QStringLiteral("#946515"), 24, 11, 10);
    }
}

void MainWindow::activateWarning(const GuardSample &sample)
{
    m_guardWarning = true;
    m_pendingDistractCount = 0;
    m_warningTarget = targetFromSample(sample);
    const qint64 limitMs = qint64(m_settings.warnMinutes) * 60000;
    const qint64 remMs = qMax<qint64>(0, limitMs - m_distractAccumMs);
    if (remMs <= 0) {
        m_budgetExhausted = true;
        m_guardWarning = false;
        enforceNow();
        return;
    }
    ++m_warningShowCount;
    if (m_toast)
        m_toast->dismiss();
    if (m_popup)
        m_popup->showFor(m_sessionName, sample.displayForPopup(), remMs, m_warningShowCount - 1);
    m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    if (m_settings.soundEnabled)
        Sound::playWarning();
    setPill(m_guardPill, QStringLiteral("分心警告"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 24, 11, 10);
    refreshRing();
    refreshGuardPolicyUi();
    refreshHeaderPills();
    updateTrayTooltip();
}

void MainWindow::deactivateWarning(bool resetClock)
{
    m_guardWarning = false;
    m_pendingDistractCount = 0;
    if (m_popup)
        m_popup->hide();
    if (resetClock && m_state == TimerState::Running)
        m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    if (m_state == TimerState::Running && !m_enforcing && m_settings.guardEnabled)
        setPill(m_guardPill, QStringLiteral("守护中"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 24, 11, 10);
    refreshRing();
    refreshGuardPolicyUi();
    refreshHeaderPills();
    updateTrayTooltip();
}

void MainWindow::enforceNow()
{
    if (m_enforcing || m_state != TimerState::Running)
        return;
    m_enforcing = true;
    m_guardWarning = false;
    m_pendingDistractCount = 0;
    if (m_popup && m_popup->isVisible())
        m_popup->setEnforcing();
    else if (m_popup)
        m_popup->hide();
    setPill(m_guardPill, QStringLiteral("正在处理"), QStringLiteral("#FCE2DC"), QStringLiteral("#C03727"), 24, 11, 10);
    refreshGuardPolicyUi();
    refreshRing();
    refreshHeaderPills();
    updateTrayTooltip();
    m_guard->enforceTarget(m_sessionToken, m_warningTarget);
}

void MainWindow::handleEnforcementFinished(quint64 sessionId, bool ok, const QString &message)
{
    if (sessionId != m_sessionToken)
        return;
    m_enforcing = false;
    if (m_state != TimerState::Running)
        return;
    m_guardWarning = false;
    m_pendingDistractCount = 0;
    m_budgetExhausted = true;
    m_postEnforceLock = true;
    m_enforcedTarget = m_warningTarget;
    if (m_popup)
        m_popup->hide();
    m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    setPill(m_guardPill, ok ? QStringLiteral("已达阈值") : QStringLiteral("需手动关闭"),
            ok ? QStringLiteral("#F7EDD9") : QStringLiteral("#FCE2DC"),
            ok ? QStringLiteral("#946515") : QStringLiteral("#C03727"), 24, 11, 10);
    refreshGuardPolicyUi();
    refreshRing();
    refreshHeaderPills();
    updateTrayTooltip();
    if (m_tray)
        m_tray->showMessage(QStringLiteral("专注守护"), message,
                            ok ? QSystemTrayIcon::Information : QSystemTrayIcon::Warning, 3200);
}

void MainWindow::onAskPrimary()
{
    if (m_state != TimerState::Running || m_askKind == AskKind::None)
        return;
    const AskKind kind = m_askKind;
    const GuardSample sample = m_askSample;
    clearAskPopup();

    if (kind == AskKind::Ambiguous) {
        // 用户确认“这是学习内容”：本轮信任当前页面/应用。
        m_postTrustCooldownUntilMs = QDateTime::currentMSecsSinceEpoch() + 2600;
        if (m_hasSample)
            m_guard->trustCurrent(m_sessionToken);
        m_pendingDistractCount = 0;
        if (m_guardWarning)
            deactivateWarning(true);
        if (m_settings.guardEnabled) {
            setPill(m_guardPill, QStringLiteral("守护中"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 24, 11, 10);
            m_guardDecision->setText(QStringLiteral("相关"));
            m_guardDecision->setStyleSheet(QStringLiteral("font-size:11px; font-weight:700; color:#2F7350;"));
            m_guardDecision->show();
            m_guardReason->setFullText(QStringLiteral("你已确认当前页面为学习内容"));
        }
        refreshGuardPolicyUi();
        refreshHeaderPills();
        updateTrayTooltip();
        return;
    }

    // 用户确认切换本轮用途：保留已进行的计时，重置分心额度，守护规则立即按新用途生效。
    switchSessionTask(sample.suggestedTask, sample.suggestedLabel);
}

void MainWindow::onAskSecondary()
{
    if (m_state != TimerState::Running || m_askKind == AskKind::None)
        return;
    const GuardSample sample = m_askSample;
    clearAskPopup();
    if (sample.hwnd == 0)
        return;
    m_guard->rejectCurrent(m_sessionToken);
    activateWarning(sample);
}

void MainWindow::switchSessionTask(const QString &newTask, const QString &label)
{
    if (m_state != TimerState::Running)
        return;
    const QString clean = Model::normalizeTaskName(newTask);
    if (clean.isEmpty() || clean == m_sessionName)
        return;

    m_sessionName = clean;
    if (m_purposeEdit)
        m_purposeEdit->setText(clean);
    onPurposeEdited();

    m_distractAccumMs = 0;
    m_budgetExhausted = false;
    m_postEnforceLock = false;
    m_guardWarning = false;
    m_enforcing = false;
    m_pendingDistractCount = 0;
    m_pendingTarget = GuardTarget{};
    m_warningTarget = GuardTarget{};
    m_enforcedTarget = GuardTarget{};
    m_othersugTarget = GuardTarget{};
    m_othersugStreak = 0;
    m_ambiguousTarget = GuardTarget{};
    m_ambiguousStreak = 0;
    m_postTrustCooldownUntilMs = 0;
    m_lastTickMs = QDateTime::currentMSecsSinceEpoch();
    resetStillTracking();
    if (m_popup)
        m_popup->hide();
    if (m_askPopup)
        m_askPopup->hide();
    if (m_settings.guardEnabled)
        m_guard->updatePolicy(m_sessionToken, m_sessionName, m_settings);

    if (m_settings.guardEnabled) {
        setPill(m_guardPill, QStringLiteral("待采样"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 24, 11, 10);
        m_guardDecision->setText(QStringLiteral("已切换"));
        m_guardDecision->setStyleSheet(QStringLiteral("font-size:11px; font-weight:700; color:#2F7350;"));
        m_guardDecision->show();
        m_guardReason->setFullText(QStringLiteral("本轮用途已切换为「%1」，分心额度已重置").arg(clean));
    }
    refreshRing();
    refreshGuardPolicyUi();
    refreshHeaderPills();
    updateTrayState();
    if (m_tray) {
        const QString note = label.trimmed().isEmpty()
            ? QStringLiteral("本轮已切换为「%1」，倒计时继续，分心额度已重置。").arg(clean)
            : QStringLiteral("检测到「%1」内容，本轮已切换为「%2」，倒计时继续。").arg(label, clean);
        m_tray->showMessage(QStringLiteral("已切换专注用途"), note, Theme::appIcon(), 3200);
    }
}

void MainWindow::trustCurrentPage()
{
    if (m_state != TimerState::Running)
        return;
    clearAskPopup();
    m_postTrustCooldownUntilMs = QDateTime::currentMSecsSinceEpoch() + 2600;
    if (m_hasSample)
        m_guard->trustCurrent(m_sessionToken);
    if (m_guardWarning)
        deactivateWarning(true);
    else if (m_popup)
        m_popup->hide();
    m_pendingDistractCount = 0;
    if (m_settings.guardEnabled) {
        setPill(m_guardPill, QStringLiteral("守护中"), QStringLiteral("#E4F1E8"), QStringLiteral("#2F7350"), 24, 11, 10);
        m_guardDecision->setText(QStringLiteral("相关"));
        m_guardDecision->setStyleSheet(QStringLiteral("font-size:11px; font-weight:700; color:#2F7350;"));
        m_guardDecision->show();
        m_guardReason->setFullText(QStringLiteral("你已把当前页面标记为学习内容"));
    }
}

/* ========================================================================== */
/* 规则对话框、引导、托盘恢复与退出                                           */
/* ========================================================================== */

void MainWindow::editRules()
{
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("ruleDialog"));
    dlg.setWindowTitle(QStringLiteral("判定规则"));
    dlg.setModal(true);
    dlg.resize(660, 600);

    auto *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(26, 22, 26, 20);
    lay->setSpacing(8);

    auto *title = makeLabel(QStringLiteral("判定规则"));
    title->setStyleSheet(QStringLiteral("font-size:20px; font-weight:700; color:#2B2323;"));
    lay->addWidget(title);
    auto *intro = makeLabel(QStringLiteral("每行一个程序名或网站域名，也可以用逗号分隔。信任项始终算相关，屏蔽项始终算分心；它们优先于自动判定，只保存在本机。"), QStringLiteral("hint"));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    lay->addSpacing(4);

    lay->addWidget(makeLabel(QStringLiteral("始终信任（算作相关）"), QStringLiteral("settingTitle")));
    lay->addWidget(makeLabel(QStringLiteral("例如：vscode.exe、bilibili.com"), QStringLiteral("tinyHint")));
    auto *trustedEdit = new QPlainTextEdit;
    trustedEdit->setObjectName(QStringLiteral("ruleEdit"));
    trustedEdit->setFixedHeight(138);
    trustedEdit->setPlainText(m_settings.trustedRules.join(QLatin1Char('\n')));
    trustedEdit->setPlaceholderText(QStringLiteral("每行一个，例如：\nvscode.exe\nbilibili.com"));
    lay->addWidget(trustedEdit);
    lay->addSpacing(4);

    lay->addWidget(makeLabel(QStringLiteral("始终屏蔽（算作分心）"), QStringLiteral("settingTitle")));
    lay->addWidget(makeLabel(QStringLiteral("例如：steam.exe、douyin.com"), QStringLiteral("tinyHint")));
    auto *blockedEdit = new QPlainTextEdit;
    blockedEdit->setObjectName(QStringLiteral("ruleEdit"));
    blockedEdit->setFixedHeight(138);
    blockedEdit->setPlainText(m_settings.blockedRules.join(QLatin1Char('\n')));
    blockedEdit->setPlaceholderText(QStringLiteral("每行一个，例如：\nsteam.exe\ndouyin.com"));
    lay->addWidget(blockedEdit);
    lay->addStretch(1);

    auto *btns = new QHBoxLayout;
    btns->setContentsMargins(0, 4, 0, 0);
    btns->setSpacing(10);
    btns->addStretch(1);
    auto *cancelBtn = new QPushButton(QStringLiteral("取消"));
    cancelBtn->setObjectName(QStringLiteral("outlineBtn"));
    cancelBtn->setFixedHeight(38);
    cancelBtn->setMinimumWidth(92);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    auto *saveBtn = new QPushButton(QStringLiteral("保存规则"));
    saveBtn->setObjectName(QStringLiteral("primaryBtn"));
    saveBtn->setFixedHeight(40);
    saveBtn->setMinimumWidth(116);
    saveBtn->setCursor(Qt::PointingHandCursor);
    saveBtn->setDefault(true);
    btns->addWidget(cancelBtn);
    btns->addWidget(saveBtn);
    lay->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    if (dlg.exec() != QDialog::Accepted)
        return;

    m_settings.trustedRules = parseRuleLines(trustedEdit->toPlainText());
    m_settings.blockedRules = parseRuleLines(blockedEdit->toPlainText());
    m_storage.saveSettings(m_settings);
    refreshRulesSummary();
    if (m_state == TimerState::Running)
        m_guard->updatePolicy(m_sessionToken, m_sessionName, m_settings);
}

void MainWindow::showGuideIfNeeded()
{
    if (m_settings.guideSeen)
        return;
    if (!isVisible() || isMinimized() || !m_stack || m_stack->currentIndex() != 0)
        return;
    if (m_state != TimerState::Idle)
        return;
    QTimer::singleShot(150, this, [this]() {
        if (!m_settings.guideSeen && isVisible() && !isMinimized() && m_stack->currentIndex() == 0
            && m_state == TimerState::Idle)
            showGuideNow();
    });
}

void MainWindow::showGuideNow()
{
    if (!m_guide)
        return;
    m_guide->refreshLayout();
    m_guide->show();
    m_guide->raise();
}

void MainWindow::resetGuide()
{
    m_settings.guideSeen = false;
    m_storage.saveSettings(m_settings);
    showPage(0);
    QTimer::singleShot(180, this, [this]() {
        if (isVisible() && m_stack->currentIndex() == 0)
            showGuideNow();
    });
}

void MainWindow::restoreFromTray()
{
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
    if (QDate::currentDate() != m_uiDate)
        refreshAll();
    if (m_stack->currentIndex() == 1)
        refreshStats();
    else if (m_stack->currentIndex() == 2)
        refreshSettingsUi();
    showGuideIfNeeded();
}

void MainWindow::hideToTray(bool showTip)
{
    if (!m_tray || !QSystemTrayIcon::isSystemTrayAvailable()) {
        showMinimized();
        return;
    }
    hide();
    if (showTip && !m_trayTipShown) {
        m_tray->showMessage(QStringLiteral("番茄专注仍在后台运行"),
                            QStringLiteral("专注计时与分心守护会继续工作，点击托盘图标可恢复窗口。"),
                            Theme::appIcon(), 2800);
        m_trayTipShown = true;
    }
}

void MainWindow::requestQuit()
{
    if (m_quitting)
        return;
    if (m_state != TimerState::Idle) {
        restoreFromTray();
        if (!confirmDialog(QStringLiteral("退出番茄专注"),
                           QStringLiteral("正在专注中，退出会结束本轮并保存已专注的时长。确定退出吗？"),
                           QStringLiteral("结束并退出"), QStringLiteral("继续专注")))
            return;
    }
    quitApplication();
}

void MainWindow::quitApplication()
{
    if (m_quitting)
        return;
    m_quitting = true;
    if (m_state == TimerState::Running || m_state == TimerState::Paused) {
        if (m_popup)
            m_popup->hide();
        if (m_askPopup)
            m_askPopup->hide();
        m_enforcing = false;
        finishSession(false);
    }
    m_tickTimer->stop();
    m_dayTimer->stop();
    if (m_idleTimer)
        m_idleTimer->stop();
    if (m_toast)
        m_toast->dismiss();
    Sound::stop();
    stopGuard();
    if (m_popup)
        m_popup->hide();
    if (m_askPopup)
        m_askPopup->hide();
    if (m_tray)
        m_tray->hide();
    m_state = TimerState::Idle;
    m_reallyQuit = true;
    qApp->quit();
}

/* ========================================================================== */
/* 统计页                                                                     */
/* ========================================================================== */

void MainWindow::refreshStats()
{
    if (!m_donut)
        return;

    for (int i = 0; i < 3; ++i) {
        if (m_segBtns[i])
            m_segBtns[i]->setChecked(i == m_statsRange);
    }

    const QDate today = QDate::currentDate();
    if (m_cursorDate > today)
        m_cursorDate = today;
    const auto range = periodRange(m_statsRange, m_cursorDate);
    const QDate start = range.first;
    const QDate end = range.second;
    m_periodLabel->setText(periodTitle(m_statsRange, start, end));

    const auto todayRange = periodRange(m_statsRange, today);
    const bool canGoNext = start < todayRange.first;
    m_nextBtn->setEnabled(canGoNext);
    m_todayBtn->setEnabled(start != todayRange.first);

    QVector<SessionRecord> list;
    for (const SessionRecord &r : m_sessions) {
        const QDate d = r.start.date();
        if (d.isValid() && d >= start && d <= end)
            list.append(r);
    }

    int totalSec = 0;
    int distractSec = 0;
    int completed = 0;
    QHash<QString, int> byName;
    QHash<int, int> byDay;
    QVector<int> dayBlock(8, 0);
    for (const SessionRecord &r : list) {
        totalSec += r.seconds;
        distractSec += r.distractSeconds;
        if (r.completed)
            ++completed;
        const QString name = Model::normalizeTaskName(r.name);
        byName[name] += r.seconds;
        const QDate d = r.start.date();
        if (m_statsRange == 2)
            byDay[d.day()] += r.seconds;
        else if (m_statsRange == 1)
            byDay[d.toJulianDay() - start.toJulianDay()] += r.seconds;
        else {
            const int idx = qBound(0, r.start.time().hour() / 3, 7);
            dayBlock[idx] += r.seconds;
        }
    }

    m_metricValues[0]->setText(Model::formatDurationCn(totalSec));
    m_metricValues[1]->setText(QStringLiteral("%1 个").arg(completed));
    m_metricValues[2]->setText(Model::formatDistraction(distractSec));
    m_metricValues[3]->setText(QStringLiteral("%1 种").arg(byName.size()));

    QVector<PieSlice> slices;
    for (auto it = byName.constBegin(); it != byName.constEnd(); ++it) {
        PieSlice s;
        s.name = it.key();
        s.color = Model::colorForTask(it.key());
        s.seconds = it.value();
        slices.append(s);
    }
    std::sort(slices.begin(), slices.end(), [](const PieSlice &a, const PieSlice &b) {
        if (a.seconds != b.seconds)
            return a.seconds > b.seconds;
        return a.name < b.name;
    });
    m_donut->setSlices(slices);

    clearLayout(m_legendLayout);
    if (slices.isEmpty()) {
        auto *empty = makeLabel(QStringLiteral("暂无用途数据\n完成一颗番茄后，这里会出现彩色图例"));
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        empty->setStyleSheet(QStringLiteral("font-size:12px; color:#A09085; padding:10px 0;"));
        m_legendLayout->addWidget(empty);
        m_legendLayout->addStretch(1);
    } else {
        for (const PieSlice &s : slices) {
            auto *row = new QWidget;
            row->setFixedHeight(28);
            auto *hl = new QHBoxLayout(row);
            hl->setContentsMargins(0, 0, 0, 0);
            hl->setSpacing(8);
            auto *dot = new QLabel(row);
            dot->setFixedSize(12, 12);
            dot->setPixmap(Theme::dotPixmap(s.color.name(), 12));
            auto *name = new ElidedLabel(row);
            name->setStyleSheet(QStringLiteral("font-size:13px; font-weight:600; color:#3A2F2A;"));
            name->setFullText(s.name);
            const int pct = totalSec > 0 ? qRound(100.0 * s.seconds / totalSec) : 0;
            auto *val = makeLabel(QStringLiteral("%1 · %2%").arg(Model::formatDurationCn(s.seconds)).arg(pct));
            val->setStyleSheet(QStringLiteral("font-size:12px; font-weight:600; color:#6E5D52;"));
            val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            hl->addWidget(dot, 0, Qt::AlignVCenter);
            hl->addWidget(name, 1);
            hl->addWidget(val, 0, Qt::AlignVCenter);
            m_legendLayout->addWidget(row);
        }
        m_legendLayout->addStretch(1);
    }

    QVector<BarChartWidget::Bar> bars;
    int highlight = -1;
    bool dense = false;
    if (m_statsRange == 0) {
        for (int i = 0; i < 8; ++i) {
            BarChartWidget::Bar b;
            b.label = QString::number(i * 3);
            b.value = dayBlock[i];
            b.showLabel = true;
            bars.append(b);
        }
        m_trendHint->setText(QStringLiteral("每 3 小时一组 · 单位：分钟"));
    } else if (m_statsRange == 1) {
        for (int i = 0; i < 7; ++i) {
            const QDate d = start.addDays(i);
            BarChartWidget::Bar b;
            b.label = Model::dayName(d.dayOfWeek()).mid(1);
            b.value = byDay.value(i, 0);
            b.showLabel = true;
            bars.append(b);
            if (d == today)
                highlight = i;
        }
        m_trendHint->setText(QStringLiteral("周一至周日 · 单位：分钟"));
    } else {
        const int days = start.daysInMonth();
        dense = true;
        for (int d = 1; d <= days; ++d) {
            const QDate date(start.year(), start.month(), d);
            BarChartWidget::Bar b;
            b.label = QString::number(d);
            b.value = byDay.value(d, 0);
            b.showLabel = (d == 1 || d == 5 || d == 10 || d == 15 || d == 20 || d == 25 || d == days);
            bars.append(b);
            if (date == today)
                highlight = d - 1;
        }
        m_trendHint->setText(QStringLiteral("按日 · 单位：分钟"));
    }
    m_barChart->setData(bars, highlight, dense, QStringLiteral("这个周期还没有专注记录"));

    std::sort(list.begin(), list.end(), [](const SessionRecord &a, const SessionRecord &b) {
        return a.start > b.start;
    });
    m_recordsCount->setText(list.isEmpty() ? QStringLiteral("共 0 条") : QStringLiteral("共 %1 条").arg(list.size()));
    clearLayout(m_recordsLayout);
    if (list.isEmpty()) {
        m_recordsLayout->addWidget(makeEmptyState(QStringLiteral("这个周期还没有专注记录"),
                                                 QStringLiteral("切换到其他日期看看，或者现在开始一颗番茄"),
                                                 m_recordsContainer), 1);
    } else {
        const int count = qMin(120, list.size());
        for (int i = 0; i < count; ++i) {
            const SessionRecord &r = list.at(i);
            const QString color = Model::colorForTask(r.name).name();
            auto *row = new QWidget;
            row->setMinimumHeight(42);
            auto *hl = new QHBoxLayout(row);
            hl->setContentsMargins(0, 5, 0, 5);
            hl->setSpacing(9);
            auto *dot = new QLabel(row);
            dot->setFixedSize(12, 12);
            dot->setPixmap(Theme::dotPixmap(color, 12));
            auto *col = new QVBoxLayout;
            col->setContentsMargins(0, 0, 0, 0);
            col->setSpacing(0);
            auto *name = new ElidedLabel(row);
            name->setStyleSheet(QStringLiteral("font-size:13px; font-weight:600; color:#2F2724;"));
            name->setFullText(r.name);
            QString meta = Model::dateTimeMeta(r.start, true) + QStringLiteral(" · ") + Model::formatDurationCn(r.seconds)
                + QStringLiteral(" · ") + (r.completed ? QStringLiteral("完成") : QStringLiteral("提前结束"));
            if (r.distractSeconds > 0)
                meta += QStringLiteral(" · 分心 ") + Model::formatDistraction(r.distractSeconds);
            auto *metaLabel = makeLabel(meta, QStringLiteral("rowMeta"));
            col->addWidget(name);
            col->addWidget(metaLabel);
            hl->addWidget(dot, 0, Qt::AlignVCenter);
            hl->addLayout(col, 1);
            m_recordsLayout->addWidget(row);
            if (i + 1 < count) {
                auto *line = makeHLine();
                line->setStyleSheet(QStringLiteral("background:#F2EAE0;"));
                m_recordsLayout->addWidget(line);
            }
        }
        m_recordsLayout->addStretch(1);
    }
}

/* ========================================================================== */
/* 窗口事件                                                                   */
/* ========================================================================== */

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_reallyQuit) {
        event->accept();
        return;
    }
    const bool trayOk = m_tray && QSystemTrayIcon::isSystemTrayAvailable();
    if (m_settings.closeToTray && trayOk) {
        event->ignore();
        hideToTray(true);
        return;
    }
    if (m_state != TimerState::Idle) {
        if (!confirmDialog(QStringLiteral("退出番茄专注"),
                           QStringLiteral("正在专注中，退出会结束本轮并保存已专注的时长。确定退出吗？"),
                           QStringLiteral("结束并退出"), QStringLiteral("继续专注"))) {
            event->ignore();
            return;
        }
    }
    quitApplication();
    event->ignore();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && isMinimized()) {
        if (m_settings.minimizeToTray && m_tray && QSystemTrayIcon::isSystemTrayAvailable() && !m_quitting) {
            QTimer::singleShot(0, this, [this]() { hideToTray(true); });
        }
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (m_guide && m_guide->isVisible()) {
        QTimer::singleShot(0, this, [this]() {
            if (m_guide && m_guide->isVisible())
                m_guide->refreshLayout();
        });
    }
}