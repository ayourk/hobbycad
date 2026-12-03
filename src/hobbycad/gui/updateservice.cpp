// =====================================================================
//  src/hobbycad/gui/updateservice.cpp — is there a newer HobbyCAD?
// =====================================================================
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "updateservice.h"

#include "settingvalue.h"

#include <hobbycad/settings_schema.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QLocale>
#include <QSettings>
#include <QThread>

#include <memory>

namespace hobbycad {

namespace {

/// Where the cache lives (the last result, when it was asked, what was
/// announced). Not a preference, so not in the settings schema.
constexpr const char* CacheKey = "updates/cache";

QString qs(const std::string& s)
{
    return QString::fromStdString(s);
}

}  // namespace

UpdateService::UpdateService(QObject* parent)
    : QObject(parent),
      m_feed(updates::Feed::defaultFeed()),
      m_build(updates::Build::current()),
      m_platform(updates::Platform::detect())
{
    reloadPreferences();
    m_state.cacheFromJson(QSettings().value(QLatin1String(CacheKey)).toString().toStdString());
    m_hourly.setInterval(3600 * 1000);
    connect(&m_hourly, &QTimer::timeout, this, [this] {
        if (updates::autoCheckDue(m_state.autoCheck, false, m_state.lastAttempt, m_state.lastAnswer,
                                  m_state.result.retryAfter, updates::now()))
            checkInBackground(false);
    });
}

UpdateService::~UpdateService()
{
    // A fetch gives up after its timeout; wait for it rather than destroy a
    // running thread.
    if (m_worker) {
        m_worker->wait();
        delete m_worker;
    }
}

void UpdateService::reloadPreferences()
{
    namespace keys = settings::keys;
    // A nightly build follows the nightlies until the person picks a
    // channel; any other build the releases.
    const bool chosen = QSettings().contains(QLatin1String(keys::UpdateChannel));
    m_state.channel = chosen ? updates::parseChannel(settingChoice(keys::UpdateChannel).toStdString())
                                   .value_or(updates::Channel::Releases)
                             : updates::State::defaultChannel(m_build);
    m_state.autoCheck = updates::parseAutoCheck(settingChoice(keys::UpdateAutoCheck).toStdString())
                            .value_or(updates::AutoCheck::Off);
    scheduleHourly();
    emit changed();
}

void UpdateService::updatePreferencesChanged()
{
    namespace keys = settings::keys;
    QSettings s;
    s.setValue(QLatin1String(keys::UpdateChannel), qs(updates::channelName(m_state.channel)));
    s.setValue(QLatin1String(keys::UpdateAutoCheck), qs(updates::autoCheckName(m_state.autoCheck)));
    scheduleHourly();
    emit changed();
}

void UpdateService::scheduleHourly()
{
    if (m_state.autoCheck == updates::AutoCheck::Daily)
        m_hourly.start();
    else
        m_hourly.stop();
}

void UpdateService::startAutomatic()
{
    scheduleHourly();
    // Off the start-up path: the window is up before anything is asked.
    QTimer::singleShot(3000, this, [this] {
        if (updates::autoCheckDue(m_state.autoCheck, true, m_state.lastAttempt, m_state.lastAnswer,
                                  m_state.result.retryAfter, updates::now()))
            checkInBackground(false);
    });
}

void UpdateService::store() const
{
    QSettings().setValue(QLatin1String(CacheKey), qs(m_state.cacheToJson()));
}

void UpdateService::checkInBackground(bool manual)
{
    if (m_worker)
        return;   // its result answers this request too
    if (const auto why = updates::unavailable(m_feed)) {
        m_state.note = *why;
        emit changed();
        emit checkFinished(manual);
        return;
    }
    if (!updates::beginCheck(m_state, manual, updates::now())) {
        emit changed();
        emit checkFinished(manual);
        return;
    }
    store();
    const updates::Request request = updates::makeRequest(m_feed, m_build);
    auto answer = std::make_shared<updates::HttpAnswer>();
    m_worker = QThread::create([request, answer] { *answer = updates::fetch(request); });
    connect(m_worker, &QThread::finished, this, [this, answer, manual] {
        m_worker->deleteLater();
        m_worker = nullptr;
        const auto found =
            updates::finishCheck(m_state, *answer, m_feed, m_build, m_platform, updates::now());
        store();
        emit changed();
        emit checkFinished(manual);
        if (found)
            emit updateFound(resultText(m_state.channel), pageUrl(m_state.channel));
    });
    m_worker->start();
    emit changed();
}

std::optional<updates::Found> UpdateService::runUpdateCheck()
{
    // The command line waits for its answer; the window keeps painting.
    QEventLoop loop;
    bool done = false;
    const auto connection = connect(this, &UpdateService::checkFinished, &loop, [&done, &loop](bool) {
        done = true;
        loop.quit();
    });
    checkInBackground(true);
    if (!done && m_worker)
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    disconnect(connection);
    return verdict().update;
}

QString UpdateService::unavailableText() const
{
    const auto why = updates::unavailable(m_feed);
    return why ? qs(why->text()) : QString();
}

updates::Verdict UpdateService::verdict() const
{
    return verdictFor(m_state.channel);
}

updates::Verdict UpdateService::verdictFor(updates::Channel channel) const
{
    return updates::evaluate(m_state.result, m_build, channel);
}

QString UpdateService::resultText(updates::Channel channel) const
{
    if (m_worker)
        return tr("Checking for updates…");
    QString text;
    if (const auto why = updates::unavailable(m_feed); why && m_state.result.status == updates::Status::NotChecked)
        text = qs(why->text());
    else
        text = qs(verdictFor(channel).message.text());
    if (!m_state.note.empty())
        text += QLatin1Char(' ') + qs(m_state.note.text());
    return text;
}

QString UpdateService::lastCheckedText() const
{
    if (!m_state.result.checkedAt)
        return {};
    const QDateTime when = QDateTime::fromSecsSinceEpoch(m_state.result.checkedAt).toLocalTime();
    return tr("Last checked %1.").arg(QLocale().toString(when, QLocale::ShortFormat));
}

QString UpdateService::pageUrl(updates::Channel channel) const
{
    return qs(updates::pageFor(verdictFor(channel), m_feed));
}

QString UpdateService::installText(updates::Channel channel) const
{
    const updates::Verdict v = verdictFor(channel);
    if (!v.update)
        return {};
    if (!v.update->app.empty())
        return tr("For this computer: %1").arg(qs(v.update->app.name));
    if (updates::packageManaged(m_platform.kind))
        return tr("Install it with the system's package manager.");
    return {};
}

QString UpdateService::buildText() const
{
    QString commit = m_build.commit.empty() ? tr("commit unknown")
                                            : tr("commit %1").arg(qs(m_build.commit.substr(0, 7)));
    if (m_build.commitDate)
        commit += QStringLiteral(", ")
                  + QDateTime::fromSecsSinceEpoch(m_build.commitDate).toLocalTime().date().toString(Qt::ISODate);
    if (m_build.modified)
        commit += QStringLiteral(", ") + tr("modified");
    return QStringLiteral("%1 (%2)").arg(qs(m_build.display), commit);
}

}  // namespace hobbycad
