#pragma once

#include "guard_service.h"
#include "models.h"
#include "storage.h"
#include "widgets.h"

#include <QDate>
#include <QMainWindow>
#include <QVector>

class QAction;
class QButtonGroup;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QSystemTrayIcon;
class QTimer;
class QVBoxLayout;

enum class TimerState {
    Idle,
    Running,
    Paused
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(bool startMinimized = false, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void onTick();
    void handleGuardSample(const GuardSample &sample);
    void handleEnforcementFinished(quint64 sessionId, bool ok, const QString &message);

private:
    // ---------- UI 构建 ----------
    void buildUi();
    QWidget *buildSidebar();
    QWidget *buildFocusPage();
    QWidget *buildStatsPage();
    QWidget *buildSettingsPage();
    void buildTray();
    void initGuard();
    void connectSignals();

    // ---------- 页面导航与整体刷新 ----------
    void showPage(int index);
    void refreshAll();
    void refreshHeaderPills();
    void refreshSidebarToday();
    void refreshTodayOverview();
    void refreshRecent();
    void refreshDurationChips();
    void refreshRing();
    void refreshGuardIdle();
    void refreshGuardPolicyUi();
    void refreshStats();
    void refreshSettingsUi();
    void refreshRulesSummary();
    void updateInputLock();
    void updatePrimaryButton();
    void updateTrayState();
    void updateTrayTooltip();

    // ---------- 专注会话 ----------
    void onPrimaryClicked();
    void startSession();
    void pauseSession();
    void resumeSession();
    void requestEndSession();
    void completeSession();
    void finishSession(bool completed);
    void resetToIdle();
    void startGuardForSession();
    void stopGuard();
    QString currentIdleTaskName() const;

    // ---------- 静止画面提醒 ----------
    void onIdleNudgeCheck();
    void resetStillTracking();
    void showIdleNudge();

    // ---------- 守护状态机 ----------
    GuardTarget targetFromSample(const GuardSample &sample) const;
    static bool sameTarget(const GuardTarget &a, const GuardTarget &b);
    void updateGuardSampleUi(const GuardSample &sample);
    void activateWarning(const GuardSample &sample);
    void deactivateWarning(bool resetClock);
    void enforceNow();
    void clearWarningWithoutUi();
    void trustCurrentPage();
    void clearAskPopup();
    void onAskPrimary();
    void onAskSecondary();
    void switchSessionTask(const QString &newTask, const QString &label);
    bool sameSampleTarget(const GuardSample &a, const GuardSample &b) const;

    // ---------- 设置事件 ----------
    void onPurposeEdited();
    void applyPreset(const QString &name);
    void onDurationChipClicked(int minutes);
    void onFocusDefaultChanged(int minutes);
    void onWarnMinutesChanged(int minutes);
    void onGuardToggled(bool on);
    void applySoundStyle(const QString &styleId, bool withPreview);
    void editRules();
    void resetGuide();

    // ---------- 托盘与引导 ----------
    void restoreFromTray();
    void hideToTray(bool showTip);
    void requestQuit();
    void quitApplication();
    void showGuideIfNeeded();
    void showGuideNow();
    bool confirmDialog(const QString &title, const QString &text, const QString &acceptText,
                       const QString &rejectText);

    Storage m_storage;
    AppSettings m_settings;
    QVector<SessionRecord> m_sessions;
    QDate m_uiDate;

    // 主框架
    QStackedWidget *m_stack = nullptr;
    QPushButton *m_nav[3] = {nullptr, nullptr, nullptr};
    QLabel *m_pageTitle = nullptr;
    QLabel *m_pageSubtitle = nullptr;
    QLabel *m_headerDate = nullptr;
    QLabel *m_headerGuard = nullptr;
    QLabel *m_sideToday = nullptr;

    // 专注页
    QWidget *m_focusPage = nullptr;
    QLineEdit *m_purposeEdit = nullptr;
    QAction *m_purposeColorAction = nullptr;
    QButtonGroup *m_presetGroup = nullptr;
    QVector<QPushButton *> m_presetChips;
    QButtonGroup *m_durationGroup = nullptr;
    QHBoxLayout *m_durationLayout = nullptr;
    QVector<QPushButton *> m_durationChips;
    TimerRing *m_ring = nullptr;
    QPushButton *m_primaryBtn = nullptr;
    QPushButton *m_endBtn = nullptr;
    GuideOverlay *m_guide = nullptr;

    QLabel *m_overviewDate = nullptr;
    QLabel *m_overviewMinutes = nullptr;
    QLabel *m_overviewTomatoes = nullptr;
    QLabel *m_overviewDistract = nullptr;
    QLabel *m_recentCount = nullptr;
    QVBoxLayout *m_recentLayout = nullptr;

    QLabel *m_guardPill = nullptr;
    QLabel *m_guardDot = nullptr;
    ElidedLabel *m_guardWindow = nullptr;
    QLabel *m_guardDecision = nullptr;
    ElidedLabel *m_guardReason = nullptr;
    QLabel *m_budgetLabel = nullptr;
    QProgressBar *m_budgetBar = nullptr;
    QLabel *m_budgetHint = nullptr;

    // 统计页
    QPushButton *m_segBtns[3] = {nullptr, nullptr, nullptr};
    QLabel *m_periodLabel = nullptr;
    QPushButton *m_prevBtn = nullptr;
    QPushButton *m_nextBtn = nullptr;
    QPushButton *m_todayBtn = nullptr;
    QLabel *m_metricValues[4] = {nullptr, nullptr, nullptr, nullptr};
    DonutChart *m_donut = nullptr;
    QScrollArea *m_legendScroll = nullptr;
    QWidget *m_legendContainer = nullptr;
    QVBoxLayout *m_legendLayout = nullptr;
    BarChartWidget *m_barChart = nullptr;
    QLabel *m_trendHint = nullptr;
    QLabel *m_recordsCount = nullptr;
    QScrollArea *m_recordsScroll = nullptr;
    QWidget *m_recordsContainer = nullptr;
    QVBoxLayout *m_recordsLayout = nullptr;
    int m_statsRange = 0; // 0 日 / 1 周 / 2 月
    QDate m_cursorDate;

    // 设置页
    NumberStepper *m_focusStepper = nullptr;
    NumberStepper *m_warnStepper = nullptr;
    ToggleSwitch *m_guardToggle = nullptr;
    ToggleSwitch *m_soundToggle = nullptr;
    QPushButton *m_soundStyleBtn = nullptr;
    QPushButton *m_soundPreviewBtn = nullptr;
    ToggleSwitch *m_idleNudgeToggle = nullptr;
    NumberStepper *m_idleNudgeStepper = nullptr;
    ToggleSwitch *m_autoStartToggle = nullptr;
    ToggleSwitch *m_minimizeToggle = nullptr;
    ToggleSwitch *m_closeToggle = nullptr;
    QPushButton *m_rulesBtn = nullptr;
    QLabel *m_rulesSummary = nullptr;
    QLabel *m_dataPathLabel = nullptr;
    QPushButton *m_guideResetBtn = nullptr;
    QPushButton *m_openDataBtn = nullptr;

    // 运行状态
    TimerState m_state = TimerState::Idle;
    int m_selectedDurationMin = 25;
    qint64 m_totalMs = 25 * 60 * 1000;
    qint64 m_remainingMs = 25 * 60 * 1000;
    qint64 m_distractAccumMs = 0;
    qint64 m_lastTickMs = 0;
    QDateTime m_sessionStart;
    QString m_sessionName;
    bool m_loading = false;

    QTimer *m_tickTimer = nullptr;
    QTimer *m_dayTimer = nullptr;
    QTimer *m_idleTimer = nullptr;

    // 静止画面提醒状态
    quintptr m_stillHwnd = 0;
    QString m_stillTitle;
    qint64 m_stillSinceMs = 0;
    qint64 m_lastNudgeMs = 0;
    int m_nudgeCount = 0;

    // 守护状态
    GuardService *m_guard = nullptr;
    WarningPopup *m_popup = nullptr;
    AskPopup *m_askPopup = nullptr;
    ToastPopup *m_toast = nullptr;
    enum class AskKind { None, Ambiguous, Switch };
    AskKind m_askKind = AskKind::None;
    GuardSample m_askSample;
    int m_askCountdownSec = 0;
    GuardTarget m_othersugTarget;
    int m_othersugStreak = 0;
    GuardTarget m_ambiguousTarget;
    int m_ambiguousStreak = 0;
    quint64 m_guardCounter = 0;
    quint64 m_sessionToken = 0;
    bool m_hasSample = false;
    GuardSample m_lastSample;
    bool m_guardWarning = false;
    bool m_enforcing = false;
    bool m_budgetExhausted = false;
    bool m_postEnforceLock = false;
    int m_pendingDistractCount = 0;
    GuardTarget m_pendingTarget;
    GuardTarget m_warningTarget;
    GuardTarget m_enforcedTarget;
    qint64 m_postTrustCooldownUntilMs = 0;
    int m_warningShowCount = 0;

    // 托盘与退出
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    QAction *m_actToggle = nullptr;
    QAction *m_actEnd = nullptr;
    QAction *m_actShow = nullptr;
    bool m_trayTipShown = false;
    bool m_quitting = false;
    bool m_reallyQuit = false;
};