// =====================================================================
//  src/hobbycad/gui/commandaccess.cpp — other programs running commands here
// =====================================================================
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "commandaccess.h"

#include "clipanel.h"

#include <hobbycad/core.h>

namespace hobbycad {

namespace {

/// Often enough that a command feels immediate; a poll with nothing
/// waiting is a handful of non-blocking system calls.
constexpr int kPollIntervalMs = 20;

}  // namespace

CommandAccess::CommandAccess(QObject* parent) : QObject(parent)
{
    m_timer.setInterval(kPollIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &CommandAccess::pollOnce);
}

CommandAccess::~CommandAccess() = default;

void CommandAccess::setPanel(CliPanel* panel)
{
    m_panel = panel;
}

void CommandAccess::setEnabled(bool on)
{
    if (on == m_server.isListening() && (on || m_problem.isEmpty()))
        return;
    m_problem.clear();
    if (on) {
        std::string error;
        if (m_server.listen(remote::defaultCommandEndpoint(),
                            remote::encodeGreeting(hobbycad::version()), error)) {
            m_timer.start();
        } else {
            m_problem = QString::fromStdString(error);
        }
    } else {
        m_timer.stop();
        m_server.close();
    }
    emit stateChanged();
}

bool CommandAccess::isListening() const
{
    return m_server.isListening();
}

QString CommandAccess::endpoint() const
{
    return QString::fromStdString(m_server.endpoint());
}

void CommandAccess::pollOnce()
{
    m_server.poll([this](const remote::CommandRequest& request) {
        if (!m_panel) {
            remote::CommandReply reply;
            reply.ok = false;
            reply.error = tr("HobbyCAD has no command panel open to run commands in.")
                              .toStdString();
            return reply;
        }
        remote::CommandReply reply =
            m_panel->runRemoteCommand(QString::fromStdString(request.command));
        if (request.verbose && m_annotator)
            m_annotator(request, reply);
        emit commandRun(QString::fromStdString(request.command), reply.ok);
        return reply;
    });
}

}  // namespace hobbycad
