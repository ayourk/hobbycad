// =====================================================================
//  tests/remote/server.cpp — command access: messages and the local endpoint
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  Drives LocalCommandServer the way a client does, over a real socket,
//  in one thread: each step polls the server and reads what came back.
//  Unix only; the Windows named pipe is exercised in the Windows VM.

#include <hobbycad/remote/command_protocol.h>
#include <hobbycad/remote/local_command_server.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace hobbycad::remote;

static int g_failures = 0;
static void check(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++g_failures;
}

static bool contains(const std::string& s, const char* part)
{
    return s.find(part) != std::string::npos;
}

static int connectTo(const std::string& path)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof addr.sun_path - 1);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        ::close(fd);
        return -1;
    }
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    return fd;
}

static void sendAll(int fd, const std::string& data)
{
    std::size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::send(fd, data.data() + done, data.size() - done, 0);
        if (n > 0)
            done += std::size_t(n);
        else if (errno != EAGAIN && errno != EINTR)
            return;
    }
}

/// Poll the server and collect what the client receives until `lines`
/// complete lines have arrived (or the attempts run out).
static std::vector<std::string> pump(LocalCommandServer& server,
                                     const LocalCommandServer::Handler& handler, int fd,
                                     std::string& pending, std::size_t lines)
{
    std::vector<std::string> got;
    for (int attempt = 0; attempt < 2000 && got.size() < lines; ++attempt) {
        server.poll(handler);
        char buf[4096];
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n > 0)
            pending.append(buf, std::size_t(n));
        std::size_t nl;
        while ((nl = pending.find('\n')) != std::string::npos) {
            got.push_back(pending.substr(0, nl));
            pending.erase(0, nl + 1);
        }
        if (n <= 0)
            ::usleep(1000);
    }
    return got;
}

static CommandReply echoHandler(const CommandRequest& r)
{
    CommandReply reply;
    if (r.command == "boom")
        throw std::runtime_error("kaboom");
    if (r.command.rfind("fail", 0) == 0) {
        reply.ok = false;
        reply.error = "Error: " + r.command;
        return reply;
    }
    reply.output = "ran: " + r.command;
    return reply;
}

int main()
{
    // Unbuffered: if the alarm below ends a hung run, every result printed
    // before the hang must still be there to say what broke.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("Command access tests\n");
    ::alarm(120);   // a hang is a failure, not a wait

    // ---- the messages -------------------------------------------------
    {
        CommandRequest r;
        std::string err;
        check(parseRequest(R"({"id": 7, "command": "create sketch XY"})", r, err)
                  && r.command == "create sketch XY" && r.idJson == "7",
              "a request with a number id parses");
        check(parseRequest(R"({"id": "a1", "command": "help"})", r, err) && r.idJson == "\"a1\"",
              "a string id is kept as JSON text");
        check(parseRequest(R"({"command": "help"})", r, err) && r.idJson == "null",
              "no id is null");
        check(!parseRequest("help", r, err), "a bare line is refused: requests are JSON");
        check(!parseRequest(R"({"id": 1})", r, err) && contains(err, "command"),
              "no command string is refused, saying so");
        check(!parseRequest(R"({"command": "line 0,0 1,1\nsave"})", r, err),
              "a command holding a line break is refused");

        check(!parseRequest(R"({"command": "help", "x": [[[[[[1]]]]]]})", r, err)
                  && contains(err, "nested"),
              "a request nested past the limit is refused before parsing");
        check(!parseRequest(std::string(R"({"command": ")") + std::string(1000000, '[') + "\"}",
                            r, err),
              "a million brackets inside the command string are a long command, not nesting");
        check(!parseRequest(R"({"command": "help\u0000rm"})", r, err)
                  && contains(err, "control"),
              "a NUL in the command is refused");
        check(!parseRequest(R"({"command": "help\u001b[2J"})", r, err),
              "an escape character in the command is refused");
        check(parseRequest(R"({"command": "text \"a\tb\""})", r, err),
              "a tab is allowed");
        check(!parseRequest(std::string(R"({"command": ")") + std::string(kMaxCommandBytes + 1, 'a') + "\"}",
                            r, err) && contains(err, "too long"),
              "a command over the length limit is refused");

        CommandReply reply;
        reply.idJson = "\"a1\"";
        reply.ok = false;
        reply.output = "café";
        reply.error = "Error: \"quoted\"";
        const std::string text = encodeReply(reply);
        check(!text.empty() && text.back() == '\n'
                  && text.find('\n') == text.size() - 1,
              "a reply is exactly one line");
        CommandReply back;
        check(parseReply(text.substr(0, text.size() - 1), back, err) && !back.ok
                  && back.idJson == "\"a1\"" && back.output == "café"
                  && back.error == "Error: \"quoted\"",
              "a reply round-trips: id, ok, output, error");

        CommandReply bad;
        bad.output = std::string("name: \xff\xfe.hcad");
        check(contains(encodeReply(bad), "name:"),
              "output that is not UTF-8 still goes out, repaired");

        CommandRequest req;
        req.idJson = "42";
        req.command = "save";
        CommandRequest again;
        const std::string reqText = encodeRequest(req);
        check(parseRequest(reqText.substr(0, reqText.size() - 1), again, err)
                  && again.command == "save" && again.idJson == "42",
              "a request round-trips");
        CommandRequest quiet, loud;
        check(parseRequest(R"({"command": "zoom 50"})", quiet, err) && !quiet.verbose
                  && parseRequest(R"({"command": "zoom 50", "verbose": true})", loud, err)
                  && loud.verbose,
              "verbose is off unless the request asks for it");
        CommandRequest odd;
        check(parseRequest(R"({"command": "x", "verbose": "yes"})", odd, err) && !odd.verbose,
              "a verbose that is not true/false is off");
        CommandReply plain;
        check(!contains(encodeReply(plain), "state") && !contains(encodeReply(plain), "hints"),
              "a reply without state or hints does not mention them");
        CommandReply annotated;
        annotated.ok = false;
        annotated.state = {{"mode", "reduced"}, {"viewport", "off"}};
        annotated.hints = {"This window is in Reduced Mode."};
        const std::string annotatedText = encodeReply(annotated);
        CommandReply annotatedBack;
        check(parseReply(annotatedText.substr(0, annotatedText.size() - 1), annotatedBack, err)
                  && annotatedBack.state.size() == 2 && annotatedBack.hints.size() == 1
                  && annotatedBack.hints[0] == "This window is in Reduced Mode.",
              "state and hints round-trip");

        check(contains(encodeGreeting("1.2.3"), "\"protocol\":1")
                  && contains(encodeGreeting("1.2.3"), "\"hobbycad\":\"1.2.3\""),
              "the greeting names the program and the protocol");
    }

    // ---- where it listens ---------------------------------------------
    {
        ::setenv("HOBBYCAD_COMMAND_ENDPOINT", "/somewhere/x.sock", 1);
        check(defaultCommandEndpoint() == "/somewhere/x.sock",
              "HOBBYCAD_COMMAND_ENDPOINT overrides the endpoint");
        ::unsetenv("HOBBYCAD_COMMAND_ENDPOINT");
        ::setenv("XDG_RUNTIME_DIR", "/run/user/4242", 1);
        check(defaultCommandEndpoint() == "/run/user/4242/hobbycad/command.sock",
              "the runtime directory is used when there is one");
        ::unsetenv("XDG_RUNTIME_DIR");
#ifndef __APPLE__
        check(defaultCommandEndpoint()
                  == "/tmp/hobbycad-" + std::to_string(::geteuid()) + "/command.sock",
              "otherwise a per-user directory in /tmp");
#endif
    }

    // ---- a live server ------------------------------------------------
    char tmpl[] = "/tmp/hc-remote-XXXXXX";
    const std::string dir = ::mkdtemp(tmpl);
    const std::string sockDir = dir + "/hobbycad";
    const std::string path = sockDir + "/command.sock";

    LocalCommandServer server;
    std::string err;
    check(server.listen(path, encodeGreeting("test"), err) && server.isListening(),
          "it listens, creating its private directory");
    struct stat st {};
    check(::stat(sockDir.c_str(), &st) == 0 && (st.st_mode & 0777) == 0700,
          "the directory is mode 0700");
    check(::stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600,
          "the socket is mode 0600");

    int fd = connectTo(path);
    check(fd >= 0, "a client connects");
    std::string pending;
    auto lines = pump(server, echoHandler, fd, pending, 1);
    check(lines.size() == 1 && contains(lines[0], "\"protocol\":1"),
          "the client is greeted first");

    // Two requests in one write and the start of a third: lines, not writes,
    // are what count.
    sendAll(fd, R"({"id":1,"command":"line 0,0 10,0"})" "\n"
                R"({"id":2,"command":"fail now"})" "\n"
                R"({"id":3,"comm)");
    lines = pump(server, echoHandler, fd, pending, 2);
    CommandReply r1, r2;
    check(lines.size() == 2 && parseReply(lines[0], r1, err) && parseReply(lines[1], r2, err),
          "two requests in one write get two replies");
    check(r1.ok && r1.idJson == "1" && r1.output == "ran: line 0,0 10,0",
          "the first reply carries its id and the command's output");
    check(!r2.ok && r2.idJson == "2" && r2.error == "Error: fail now",
          "a command's error comes back as ok false");
    sendAll(fd, R"(and":"zoom 50"})" "\n");
    lines = pump(server, echoHandler, fd, pending, 1);
    CommandReply r3;
    check(lines.size() == 1 && parseReply(lines[0], r3, err) && r3.idJson == "3"
              && r3.output == "ran: zoom 50",
          "a request split across writes is put back together");

    sendAll(fd, "not json\n" R"({"id":5,"command":"boom"})" "\n");
    lines = pump(server, echoHandler, fd, pending, 2);
    CommandReply r4, r5;
    check(lines.size() == 2 && parseReply(lines[0], r4, err) && !r4.ok
              && parseReply(lines[1], r5, err) && !r5.ok && r5.idJson == "5"
              && contains(r5.error, "kaboom"),
          "bad JSON and a throwing handler are answered, and the connection lives on");

    // Re-entry: a handler that polls again (a command that spun the event
    // loop) must not run requests inside requests.
    int inner = -1;
    LocalCommandServer::Handler reentrant = [&](const CommandRequest& r) {
        inner = server.poll(echoHandler);
        return echoHandler(r);
    };
    sendAll(fd, R"({"id":6,"command":"a"})" "\n" R"({"id":7,"command":"b"})" "\n");
    lines = pump(server, reentrant, fd, pending, 2);
    check(lines.size() == 2 && inner == 0, "poll() inside a handler does nothing");

    // A second program on the same endpoint is refused while this one lives.
    LocalCommandServer second;
    check(!second.listen(path, encodeGreeting("test"), err) && contains(err, "another"),
          "a second instance is refused, saying another HobbyCAD has it");
    check(::access(path.c_str(), F_OK) == 0, "and the refused one left the live socket alone");

    // Pipelining: many requests at once are served a few per poll, so one
    // client cannot hold the window for the whole batch.
    {
        std::string burst;
        for (int i = 0; i < 20; ++i)
            burst += R"({"id":)" + std::to_string(100 + i) + R"(,"command":"x"})" "\n";
        sendAll(fd, burst);
        ::usleep(20000);
        int first = 0;
        for (int i = 0; i < 100 && first == 0; ++i)
            first = server.poll(echoHandler);
        check(first == kMaxRequestsPerPoll, "one poll runs at most kMaxRequestsPerPoll requests");
        lines = pump(server, echoHandler, fd, pending, 20);
        check(lines.size() == 20, "and the rest are served by the next polls, none lost");
    }

    // Backpressure: a client that sends requests but never reads its
    // replies stops being served once kMaxPendingReplyBytes wait for it,
    // and is served again as it reads. A megabyte per reply.
    {
        const int slow = connectTo(path);
        std::string slowPending;
        pump(server, echoHandler, slow, slowPending, 1);   // greeting
        int handledTotal = 0;
        LocalCommandServer::Handler big = [&](const CommandRequest& r) {
            ++handledTotal;
            CommandReply reply = echoHandler(r);
            reply.output.assign(1u << 20, 'z');
            return reply;
        };
        std::string burst;
        for (int i = 0; i < 40; ++i)
            burst += R"({"id":)" + std::to_string(500 + i) + R"(,"command":"big"})" "\n";
        sendAll(slow, burst);
        for (int i = 0; i < 200; ++i)
            server.poll(big);   // the client reads nothing meanwhile
        check(handledTotal > 0 && handledTotal < 40,
              "a client that does not read stops being served before its queue runs away");
        std::vector<std::string> got;
        for (int attempt = 0; attempt < 400 && got.size() < 40; ++attempt) {
            auto more = pump(server, big, slow, slowPending, 40 - got.size());
            got.insert(got.end(), more.begin(), more.end());
        }
        check(got.size() == 40 && handledTotal == 40,
              "and once it reads, every request is served, none lost");
        ::close(slow);
        for (int i = 0; i < 50; ++i)
            server.poll(echoHandler);
    }

    // Too many connections: the ones past the limit are closed on arrival.
    {
        // Poll between connects: a blocking connect() waits once the listen
        // backlog is full, and only a poll drains it.
        std::vector<int> extra;
        for (int i = 0; i < kMaxClients + 3; ++i) {
            extra.push_back(connectTo(path));
            server.poll(echoHandler);
        }
        for (int i = 0; i < 20; ++i)
            server.poll(echoHandler);
        check(server.clientCount() <= kMaxClients, "connections past kMaxClients are refused");
        for (int x : extra)
            if (x >= 0)
                ::close(x);
        for (int i = 0; i < 50; ++i)
            server.poll(echoHandler);
    }

    // A client that hangs up while its command runs must not take the
    // server down: the reply is then written to a closed socket, which
    // raises SIGPIPE, ending the program, unless suppressed.
    {
        const int quick = connectTo(path);
        std::string quickPending;
        pump(server, echoHandler, quick, quickPending, 1);   // greeting
        int closedFd = quick;
        LocalCommandServer::Handler hangUp = [&](const CommandRequest& r) {
            if (closedFd >= 0) {
                ::close(closedFd);   // the client gives up mid-command
                closedFd = -1;
            }
            CommandReply reply = echoHandler(r);
            reply.output.assign(256 * 1024, 'y');   // more than one write
            return reply;
        };
        sendAll(quick, R"({"id":8,"command":"bye"})" "\n");
        for (int i = 0; i < 50; ++i)
            server.poll(hangUp);
        check(closedFd < 0, "a client that hangs up mid-command does not end the program");
    }

    // A request longer than any command closes that connection.
    {
        const int big = connectTo(path);
        std::string bigPending;
        pump(server, echoHandler, big, bigPending, 1);   // greeting
        const std::string chunk(64 * 1024, 'x');
        std::vector<std::string> got;
        for (int i = 0; i < 40 && got.empty(); ++i) {
            ::send(big, chunk.data(), chunk.size(), 0);
            auto more = pump(server, echoHandler, big, bigPending, 1);
            got.insert(got.end(), more.begin(), more.end());
        }
        CommandReply tooLong;
        check(!got.empty() && parseReply(got[0], tooLong, err) && !tooLong.ok
                  && contains(tooLong.error, "too long"),
              "an endless request is answered with an error");
        ::close(big);
    }

    ::close(fd);
    for (int i = 0; i < 50 && server.clientCount() > 0; ++i)
        server.poll(echoHandler);
    check(server.clientCount() == 0, "closed clients are dropped");

    server.close();
    check(::access(path.c_str(), F_OK) != 0 && !server.isListening(),
          "closing removes the socket");

    // A crash leaves the socket file behind with nobody listening.
    {
        const int stale = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un addr {};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, path.c_str(), sizeof addr.sun_path - 1);
        ::bind(stale, reinterpret_cast<sockaddr*>(&addr), sizeof addr);
        ::close(stale);   // file remains, nothing accepts
        LocalCommandServer after;
        check(after.listen(path, encodeGreeting("test"), err),
              "a stale socket left by a crash is replaced");
        after.close();
    }

    // Two programs starting at the same instant: exactly one may own the
    // endpoint. Real processes, released together, many rounds.
    {
        bool exactlyOne = true;
        for (int round = 0; round < 20 && exactlyOne; ++round) {
            int go[2];
            if (::pipe(go) != 0)
                break;
            constexpr int kRacers = 6;
            std::vector<pid_t> kids;
            for (int k = 0; k < kRacers; ++k) {
                const pid_t pid = ::fork();
                if (pid == 0) {
                    ::close(go[1]);
                    char c;
                    (void)::read(go[0], &c, 1);   // wait for the start
                    LocalCommandServer racer;
                    std::string e;
                    const bool won = racer.listen(path, encodeGreeting("race"), e);
                    ::usleep(50000);              // hold it while the others try
                    ::_exit(won ? 0 : 1);
                }
                kids.push_back(pid);
            }
            ::close(go[0]);
            ::close(go[1]);                       // EOF releases them all at once
            int winners = 0;
            for (pid_t pid : kids) {
                int status = 0;
                ::waitpid(pid, &status, 0);
                if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
                    ++winners;
            }
            exactlyOne = winners == 1;
        }
        check(exactlyOne, "of six programs starting together, exactly one listens (20 rounds)");
    }

    // Anyone who can reach the socket can run commands as this person, so a
    // directory others can enter is refused.
    {
        ::chmod(sockDir.c_str(), 0755);
        LocalCommandServer open;
        check(!open.listen(path, encodeGreeting("test"), err) && contains(err, "private"),
              "a directory open to others is refused");
        ::chmod(sockDir.c_str(), 0700);
    }

    ::unlink(path.c_str());   // the race's winner _exit()ed, as a crash would
    ::unlink((path + ".lock").c_str());
    ::rmdir(sockDir.c_str());
    ::rmdir(dir.c_str());

    std::printf("%s\n", g_failures ? "FAILURES" : "ALL PASS");
    return g_failures ? 1 : 0;
}
