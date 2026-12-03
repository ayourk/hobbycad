// =====================================================================
//  src/hobbycad/gui/commandaccess.h — other programs running commands here
// =====================================================================
//
//  The Qt front end's side of command access: it owns the library's
//  LocalCommandServer while the "Allow other programs to run commands"
//  preference is on, polls it from the event loop, and runs each request
//  through the window's command panel, so the person sees every command
//  another program sends, in the same place as their own.
//
//  The transport and the messages are the library's
//  (hobbycad/remote/), so another front end, a web one included, reuses
//  them and supplies only this glue.
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_COMMANDACCESS_H
#define HOBBYCAD_COMMANDACCESS_H

#include <hobbycad/remote/local_command_server.h>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>

namespace hobbycad {

class CliPanel;

class CommandAccess : public QObject {
    Q_OBJECT

public:
    explicit CommandAccess(QObject* parent = nullptr);
    ~CommandAccess() override;

    /// The panel requests run through; nothing runs without one.
    void setPanel(CliPanel* panel);

    /// Adds state and hints to the reply of a verbose request. Only the
    /// reply grows: what the panel shows is the same either way.
    using Annotator = std::function<void(const remote::CommandRequest&, remote::CommandReply&)>;
    void setAnnotator(Annotator annotator) { m_annotator = std::move(annotator); }

    /// Start or stop listening. Starting can fail (another HobbyCAD
    /// already listens, the socket's directory is not private); it then
    /// stays off and problem() says why.
    void setEnabled(bool on);

    bool isListening() const;
    /// Where it listens, while it does.
    QString endpoint() const;
    /// Why it is off although it was asked to listen; empty otherwise.
    QString problem() const { return m_problem; }

signals:
    /// Listening started or stopped, or starting failed.
    void stateChanged();
    /// A command another program sent has run (`ok` false: it failed).
    void commandRun(const QString& command, bool ok);

private:
    void pollOnce();

    remote::LocalCommandServer m_server;
    QTimer m_timer;
    QPointer<CliPanel> m_panel;
    Annotator m_annotator;
    QString m_problem;
};

}  // namespace hobbycad

#endif  // HOBBYCAD_COMMANDACCESS_H
