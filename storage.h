#pragma once

#include "models.h"

#include <QString>

class Storage {
public:
    Storage();

    QString dataDir() const { return m_dir; }
    QString settingsPath() const;
    QString sessionsPath() const;

    AppSettings loadSettings() const;
    void saveSettings(const AppSettings &settings) const;

    QVector<SessionRecord> loadSessions() const;
    void saveSessions(const QVector<SessionRecord> &sessions) const;

private:
    QString m_dir;
};