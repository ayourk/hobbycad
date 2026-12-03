// =====================================================================
//  src/hobbycad/gui/updateservice.h — is there a newer HobbyCAD?
// =====================================================================
//
//  The Qt front end's side of the update check: it keeps the library's
//  updates::State in QSettings, runs each fetch on a worker thread so the
//  window keeps painting, checks by itself when the preference says so,
//  and lends itself to the command line (updates::UpdateHost), so
//  `update` at the Terminal and Help > Check for Updates share one memory.
//
//  The comparison, the feed and the fetch are the library's
//  (hobbycad/update_check.h); this is only the glue.
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_UPDATESERVICE_H
#define HOBBYCAD_UPDATESERVICE_H

#include <hobbycad/update_check.h>

#include <QObject>
#include <QString>
#include <QTimer>

class QThread;

namespace hobbycad {

class UpdateService : public QObject, public updates::UpdateHost {
    Q_OBJECT

public:
    explicit UpdateService(QObject* parent = nullptr);
    ~UpdateService() override;

    // updates::UpdateHost: the command line's way in.
    updates::State& updateState() override { return m_state; }
    std::optional<updates::Found> runUpdateCheck() override;
    void updatePreferencesChanged() override;

    /// Read the channel and the automatic check again (after Preferences).
    void reloadPreferences();
    /// At start: a check if one is due, then an hourly look whether Daily's
    /// is due.
    void startAutomatic();
    /// Ask the feed now, without waiting: checkFinished() says when it is
    /// done. A check already running is not started twice.
    void checkInBackground(bool manual);

    const updates::Build& build() const { return m_build; }
    const updates::Feed& feed() const { return m_feed; }
    bool checking() const { return m_worker != nullptr; }
    /// Why this build can't check; empty when it can.
    QString unavailableText() const;
    /// The last result judged for `channel` (the saved one by default).
    updates::Verdict verdict() const;
    updates::Verdict verdictFor(updates::Channel channel) const;
    /// What to tell the person: the verdict, and why the last check did
    /// not ask when it didn't; "Checking..." while one runs.
    QString resultText(updates::Channel channel) const;
    QString lastCheckedText() const;
    QString pageUrl(updates::Channel channel) const;
    /// The update's file for this computer, or how to install it when the
    /// system's package manager does; empty when there is no update.
    QString installText(updates::Channel channel) const;
    /// "0.0.1 (commit abc1234, 2026-09-17, modified)"
    QString buildText() const;

signals:
    void changed();
    void checkFinished(bool manual);
    /// A newer version than any announced before: once per version (the
    /// nightly per commit).
    void updateFound(const QString& message, const QString& url);

private:
    void store() const;
    void scheduleHourly();

    updates::State m_state;
    updates::Feed m_feed;
    updates::Build m_build;
    updates::Platform m_platform;
    QThread* m_worker = nullptr;
    QTimer m_hourly;
};

}  // namespace hobbycad

#endif  // HOBBYCAD_UPDATESERVICE_H
