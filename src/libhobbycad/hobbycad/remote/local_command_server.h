// =====================================================================
//  src/libhobbycad/hobbycad/remote/local_command_server.h — command access endpoint
// =====================================================================
//
//  Lets another program on the same machine, run by the same person, send
//  command lines to a running HobbyCAD: an MCP bridge (tools/mcp), a
//  script, a test. A Unix-domain socket in a private directory on Linux,
//  macOS and the BSDs; a named pipe only the current user can open, and
//  that refuses remote clients, on Windows.
//
//  It is a transport and nothing more. Messages are command_protocol.h's;
//  running a command is the front end's business, handed in as a Handler,
//  because each front end runs commands through its own engine and shows
//  them its own way (the Qt GUI echoes them in its command panel). A web
//  front end would add its own transport for the same messages rather
//  than change this one.
//
//  Nothing here blocks and nothing owns a thread: the front end calls
//  poll() from its own loop (the Qt GUI from a timer), and handlers run on
//  that thread, where the project may safely be changed.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_REMOTE_LOCAL_COMMAND_SERVER_H
#define HOBBYCAD_REMOTE_LOCAL_COMMAND_SERVER_H

#include "../core.h"
#include "command_protocol.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace hobbycad {
namespace remote {

// Every client is treated as hostile, however it got here. These bound
// what one can cost: memory, connections, and time on the GUI thread.

/// A request line longer than this closes the connection after an error
/// reply: no command is that long, and the buffer must not grow forever.
constexpr std::size_t kMaxRequestBytes = 64 * 1024;
/// Connections beyond this are closed as soon as they arrive.
constexpr int kMaxClients = 8;
/// Requests run per client per poll(); the rest wait for the next one, so
/// a client sending thousands at once cannot freeze the window.
constexpr int kMaxRequestsPerPoll = 8;
/// A client that sends requests but does not read its replies stops being
/// served once this much is waiting for it; it resumes when it reads.
constexpr std::size_t kMaxPendingReplyBytes = 8u << 20;

/// Where this person's HobbyCAD listens, the same rule for the program and
/// for any client (tools/mcp/hobbycad-mcp.py repeats it):
///   1. HOBBYCAD_COMMAND_ENDPOINT, when set;
///   2. Unix: $XDG_RUNTIME_DIR/hobbycad/command.sock, else (macOS)
///      $TMPDIR/hobbycad/command.sock, else /tmp/hobbycad-<uid>/command.sock;
///   3. Windows: \\.\pipe\hobbycad-command-<user name>.
HOBBYCAD_EXPORT std::string defaultCommandEndpoint();

class HOBBYCAD_EXPORT LocalCommandServer {
public:
    using Handler = std::function<CommandReply(const CommandRequest&)>;

    LocalCommandServer();
    ~LocalCommandServer();
    LocalCommandServer(const LocalCommandServer&) = delete;
    LocalCommandServer& operator=(const LocalCommandServer&) = delete;

    /// Start accepting connections at `endpoint`; every new connection is
    /// sent `greeting` first (encodeGreeting). False, with `error` saying
    /// why, when another HobbyCAD already listens there, the socket's
    /// directory is not private to this user, or the system refuses.
    ///
    /// Unix: ownership of the endpoint is a lock on "<endpoint>.lock",
    /// held while listening and released by the system if the program
    /// dies. So two programs starting at once cannot both take it, and a
    /// socket file found while holding the lock is a crash's leftover and
    /// is replaced. Windows: the first pipe instance is the lock. A client
    /// running as a different user is refused either way (peer
    /// credentials on Unix, an owner-only pipe on Windows).
    bool listen(const std::string& endpoint, const std::string& greeting,
                std::string& error);

    /// Stop: drop every connection and remove the socket.
    void close();

    bool isListening() const;
    const std::string& endpoint() const;
    int clientCount() const;

    /// Accept waiting connections, read what clients sent, run `handler`
    /// once per complete request line and queue its reply, and write what
    /// the clients will take. Never blocks. Returns the number of requests
    /// handled. A call made from inside a handler (a command that spun the
    /// event loop) does nothing and returns 0.
    int poll(const Handler& handler);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace remote
}  // namespace hobbycad

#endif  // HOBBYCAD_REMOTE_LOCAL_COMMAND_SERVER_H
