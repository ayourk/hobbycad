// =====================================================================
//  tests/browser/commandaccess_smoke.cpp — another program's commands in the panel
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  The Qt glue over the library's endpoint: a real CommandAccess and
//  CliPanel, offscreen, and a client on a real socket. What the person
//  sees (the command echoed and marked, their half-typed input kept) and
//  what the program gets back (the reply) are both checked.
#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "clipanel.h"
#include "commandaccess.h"
#include "cliengine.h"

#include <hobbycad/remote/command_protocol.h>

using namespace hobbycad;
static int fails = 0;
static void ck(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++fails;
}

static int connectTo(const std::string& path)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof addr.sun_path, "%s", path.c_str());
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        ::close(fd);
        return -1;
    }
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    return fd;
}

/// Run the event loop (the access timer polls) until a line arrives.
static std::string nextLine(int fd, std::string& pending)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 5000) {
        const auto nl = pending.find('\n');
        if (nl != std::string::npos) {
            std::string line = pending.substr(0, nl);
            pending.erase(0, nl + 1);
            return line;
        }
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        char buf[4096];
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n > 0)
            pending.append(buf, std::size_t(n));
        else
            ::usleep(2000);
    }
    return {};
}

static void typeInto(CliPanel& panel, const QString& text)
{
    for (const QChar ch : text) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
        QApplication::sendEvent(&panel, &press);
    }
}

int main(int argc, char** argv)
{
    char tmpl[] = "/tmp/hc-access-XXXXXX";
    const std::string dir = ::mkdtemp(tmpl);
    const std::string endpoint = dir + "/hobbycad/command.sock";
    ::setenv("HOBBYCAD_COMMAND_ENDPOINT", endpoint.c_str(), 1);

    QApplication app(argc, argv);
    CliPanel panel;
    panel.show();
    int exits = 0;
    QObject::connect(&panel, &CliPanel::exitRequested, [&exits]() { ++exits; });

    CommandAccess access;
    access.setPanel(&panel);
    ck(!access.isListening() && ::access(endpoint.c_str(), F_OK) != 0,
       "off until asked: nothing listens");
    access.setEnabled(true);
    ck(access.isListening() && access.endpoint() == QString::fromStdString(endpoint),
       "turned on, it listens at the endpoint");

    const int fd = connectTo(endpoint);
    std::string pending;
    ck(fd >= 0 && nextLine(fd, pending).find("\"protocol\":1") != std::string::npos,
       "a client is greeted");

    // The person has started typing when the request arrives.
    typeInto(panel, QStringLiteral("zoo"));

    remote::CommandRequest req;
    req.idJson = "1";
    req.command = "help";
    const std::string out = remote::encodeRequest(req);
    ::send(fd, out.data(), out.size(), 0);
    remote::CommandReply reply;
    std::string err;
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && reply.ok && reply.idJson == "1"
           && reply.output.find("Available commands") != std::string::npos,
       "a command runs through the panel's engine and its output comes back");
    const QString shown = panel.toPlainText();
    ck(shown.contains(QStringLiteral("help    (remote)")),
       "the panel shows the command, marked as remote");
    ck(shown.contains(QStringLiteral("Available commands")), "and its output");
    ck(shown.endsWith(QStringLiteral("zoo")), "and the person's half-typed input is back at the prompt");

    // Verbose: the reply grows, the panel does not.
    access.setAnnotator([](const remote::CommandRequest&, remote::CommandReply& r) {
        r.state = {{"mode", "test"}};
        r.hints = {"HINT-FOR-THE-AGENT"};
    });
    req.idJson = "3";
    req.command = "version";
    req.verbose = true;
    const std::string loud = remote::encodeRequest(req);
    ::send(fd, loud.data(), loud.size(), 0);
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && reply.hints.size() == 1
           && reply.state.size() == 1,
       "a verbose request's reply carries state and hints");
    ck(!panel.toPlainText().contains(QStringLiteral("HINT-FOR-THE-AGENT")),
       "and the panel shows none of it: the person's view stays as terse as before");
    req.idJson = "4";
    req.verbose = false;
    const std::string quietReq = remote::encodeRequest(req);
    ::send(fd, quietReq.data(), quietReq.size(), 0);
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && reply.hints.empty()
           && reply.state.empty(),
       "a plain request's reply has neither");

    // A view command with no ViewHost (no views at all): it fails, says why,
    // and the reason is kept as a value a hint can be built from. Nothing
    // claims a zoom happened.
    req.idJson = "5";
    req.command = "zoom 50";
    const std::string zoom = remote::encodeRequest(req);
    ::send(fd, zoom.data(), zoom.size(), 0);
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && !reply.ok
           && panel.lastViewBlock() == view::Block::NoViews,
       "a view command with no views fails, and the reason is known");
    ck(reply.output.empty() && !panel.toPlainText().contains(QStringLiteral("Zoom set")),
       "and no confirmation is returned or shown");

    // With a ViewHost, the command reaches it as a parsed request, its own
    // answer is what comes back, and it can tell the request is remote.
    struct FakeHost : view::ViewHost {
        CliPanel* panel = nullptr;
        view::CameraCommand last;
        bool sawRemote = false;
        view::ViewResult viewportStatus() override { return {true, "status", view::Block::None}; }
        view::ViewResult setSoftwareRendering(bool) override {
            sawRemote = panel->isRunningRemote();
            return {false, "declined here", view::Block::Declined};
        }
        view::ViewResult retryViewport() override { return {true, "retrying", view::Block::None}; }
        view::ViewResult applyCamera(const view::CameraCommand& c) override {
            last = c;
            return {true, "camera moved", view::Block::None};
        }
    } host;
    host.panel = &panel;
    panel.engine()->setViewHost(&host);
    req.idJson = "6";
    req.command = "viewport camera view front";
    const std::string front = remote::encodeRequest(req);
    ::send(fd, front.data(), front.size(), 0);
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && reply.ok
           && reply.output == "camera moved" && host.last.target == view::Target::Viewport
           && host.last.op == view::CameraOp::Standard
           && host.last.standard == view::StandardView::Front,
       "viewport camera view front reaches the host as a parsed request");
    req.idJson = "7";
    req.command = "viewport software on";
    const std::string sw = remote::encodeRequest(req);
    ::send(fd, sw.data(), sw.size(), 0);
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && !reply.ok
           && reply.error == "declined here" && host.sawRemote
           && panel.lastViewBlock() == view::Block::Declined,
       "the host knows the request came from another program, and its refusal comes back");
    panel.engine()->setViewHost(nullptr);

    req.idJson = "2";
    req.command = "exit";
    const std::string bye = remote::encodeRequest(req);
    ::send(fd, bye.data(), bye.size(), 0);
    ck(remote::parseReply(nextLine(fd, pending), reply, err) && !reply.ok
           && reply.error.find("not available") != std::string::npos && exits == 0,
       "exit from another program is refused, and the window is not asked to close");

    // A second HobbyCAD on the same endpoint stays off and says why.
    CommandAccess second;
    second.setPanel(&panel);
    second.setEnabled(true);
    ck(!second.isListening() && second.problem().contains(QStringLiteral("another")),
       "a second instance stays off, saying another HobbyCAD has it");

    ::close(fd);
    access.setEnabled(false);
    ck(!access.isListening() && ::access(endpoint.c_str(), F_OK) != 0,
       "turned off, it stops listening and the socket is gone");

    const std::string lock = endpoint + ".lock";
    ::unlink(lock.c_str());
    ::rmdir((dir + "/hobbycad").c_str());
    ::rmdir(dir.c_str());

    std::printf("%s\n", fails ? "FAILURES" : "ALL PASS");
    return fails ? 1 : 0;
}
