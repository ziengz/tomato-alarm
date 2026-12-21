#pragma once

#include "classifier.h"
#include "models.h"

#include <QObject>
#include <QString>
#include <QThread>

class GuardWorker;

struct GuardSample {
    quint64 sessionId = 0;
    quintptr hwnd = 0;
    qint64 pid = 0;
    QString processName;
    QString windowTitle;
    QString pageTitle;
    QString host;
    QString url;
    bool isBrowser = false;
    bool urlFromUia = false;
    GuardDecision decision = GuardDecision::Neutral;
    QString category;
    QString reason;
    QString suggestedTask;
    QString suggestedLabel;

    QString displayForPopup() const;
    QString foregroundLine() const;
};

struct GuardTarget {
    quintptr hwnd = 0;
    qint64 pid = 0;
    QString processName;
    QString windowTitle;
    QString pageTitle;
    QString host;
    bool isBrowser = false;
    QString category;
    bool allowForceKill = false;
};

class GuardService : public QObject {
    Q_OBJECT
public:
    explicit GuardService(QObject *parent = nullptr);
    ~GuardService() override;

    void startSession(quint64 sessionId, const QString &taskName, const AppSettings &settings);
    void stopSession();
    void updatePolicy(quint64 sessionId, const QString &taskName, const AppSettings &settings);
    void trustCurrent(quint64 sessionId);
    void rejectCurrent(quint64 sessionId);
    void enforceTarget(quint64 sessionId, const GuardTarget &target);

signals:
    void sampleReady(const GuardSample &sample);
    void enforcementFinished(quint64 sessionId, bool ok, const QString &message);

private:
    QThread m_thread;
    GuardWorker *m_worker = nullptr;
};