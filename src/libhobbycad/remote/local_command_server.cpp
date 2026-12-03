// =====================================================================
//  src/libhobbycad/remote/local_command_server.cpp — command access endpoint
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include <hobbycad/remote/local_command_server.h>

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <utility>
#include <vector>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <sddl.h>
#else
#  include <cerrno>
#  include <cstring>
#  include <fcntl.h>
#  include <sys/file.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <sys/un.h>
#  include <unistd.h>
#endif

namespace hobbycad {
namespace remote {

namespace {

const char* envValue(const char* name)
{
    const char* v = std::getenv(name);
    return (v && v[0]) ? v : nullptr;
}

/// Buffers shared by both platforms' connections.
struct Buffers {
    std::string in;              ///< received, not yet a complete line
    std::string out;             ///< queued, not yet written
    bool closeAfterFlush = false;
    bool dead = false;
};

CommandReply errorReply(const std::string& idJson, const std::string& message)
{
    CommandReply reply;
    reply.idJson = idJson;
    reply.ok = false;
    reply.error = message;
    return reply;
}

/// Run the complete lines in `b.in`, at most kMaxRequestsPerPoll, and
/// queue the replies. Lines past the limit wait in the buffer for the next
/// poll. Nothing runs while too much output already waits for the client.
int runLines(Buffers& b, const LocalCommandServer::Handler& handler)
{
    int handled = 0;
    std::size_t start = 0;
    while (handled < kMaxRequestsPerPoll && b.out.size() < kMaxPendingReplyBytes) {
        const std::size_t nl = b.in.find('\n', start);
        if (nl == std::string::npos)
            break;
        std::string text = b.in.substr(start, nl - start);
        start = nl + 1;
        if (!text.empty() && text.back() == '\r')
            text.pop_back();
        if (text.find_first_not_of(" \t") == std::string::npos)
            continue;

        CommandRequest request;
        std::string problem;
        CommandReply reply;
        if (!parseRequest(text, request, problem)) {
            reply = errorReply(request.idJson, problem);
        } else {
            try {
                reply = handler(request);
                reply.idJson = request.idJson;
            } catch (const std::exception& e) {
                reply = errorReply(request.idJson, std::string("the command failed: ") + e.what());
            } catch (...) {
                reply = errorReply(request.idJson, "the command failed");
            }
        }
        b.out += encodeReply(reply);
        ++handled;
    }
    b.in.erase(0, start);
    // Only an unfinished line counts: complete ones merely wait their turn.
    if (b.in.size() > kMaxRequestBytes && b.in.find('\n') == std::string::npos) {
        b.out += encodeReply(errorReply("null", "request too long; closing the connection"));
        b.in.clear();
        b.closeAfterFlush = true;
    }
    return handled;
}

}  // namespace

// ---------------------------------------------------------------------
#ifndef _WIN32

namespace {

/// Make a descriptor non-blocking and close-on-exec, so a program the
/// session starts (an external viewer, a script) does not inherit it.
void configureFd(int fd)
{
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, ::fcntl(fd, F_GETFD, 0) | FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    // macOS and the BSDs: a write to a closed peer must not raise SIGPIPE,
    // which would end the whole program.
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;   // Linux: the same, per call
#else
constexpr int kSendFlags = 0;
#endif

/// The connecting program runs as this user. The directory's mode already
/// keeps others out; this holds even if someone loosens it later.
bool peerIsUs(int fd)
{
#if defined(__linux__)
    struct ucred cred {};
    socklen_t len = sizeof cred;
    return ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0
        && cred.uid == ::geteuid();
#else   // macOS and the BSDs
    uid_t uid = 0;
    gid_t gid = 0;
    return ::getpeereid(fd, &uid, &gid) == 0 && uid == ::geteuid();
#endif
}

std::string parentDir(const std::string& path)
{
    const auto slash = path.find_last_of('/');
    if (slash == std::string::npos)
        return ".";
    return slash == 0 ? "/" : path.substr(0, slash);
}

/// The socket's directory must exist, be ours, and be closed to everyone
/// else: anyone who can reach the socket can run commands as this person.
/// Created (one level) when missing.
bool ensurePrivateDir(const std::string& dir, std::string& error)
{
    if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) {
        error = "cannot create " + dir + ": " + std::strerror(errno);
        return false;
    }
    struct stat st {};
    if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        error = dir + " is not a directory";
        return false;
    }
    if (st.st_uid != ::geteuid() || (st.st_mode & 077) != 0) {
        error = dir + " is not private to this user (it must be owned by "
                "you with mode 0700), so command access stays off";
        return false;
    }
    return true;
}

}  // namespace

std::string defaultCommandEndpoint()
{
    if (const char* forced = envValue("HOBBYCAD_COMMAND_ENDPOINT"))
        return forced;
    if (const char* runtime = envValue("XDG_RUNTIME_DIR"); runtime && runtime[0] == '/')
        return std::string(runtime) + "/hobbycad/command.sock";
#ifdef __APPLE__
    // macOS has no XDG_RUNTIME_DIR; its TMPDIR is already per user.
    if (const char* tmp = envValue("TMPDIR"); tmp && tmp[0] == '/') {
        std::string base(tmp);
        while (base.size() > 1 && base.back() == '/')
            base.pop_back();
        return base + "/hobbycad/command.sock";
    }
#endif
    return "/tmp/hobbycad-" + std::to_string(::geteuid()) + "/command.sock";
}

struct LocalCommandServer::Impl {
    struct Client : Buffers {
        int fd = -1;
    };

    int listenFd = -1;
    int lockFd = -1;   ///< held while listening: owning it is owning the endpoint
    std::string endpoint;
    std::string greeting;
    std::vector<Client> clients;
    bool inPoll = false;

    void closeClient(Client& c)
    {
        if (c.fd >= 0)
            ::close(c.fd);
        c.fd = -1;
        c.dead = true;
    }

    void acceptAll()
    {
        for (;;) {
            const int fd = ::accept(listenFd, nullptr, nullptr);
            if (fd < 0)
                return;   // EAGAIN: nothing more waiting (or a transient error)
            if (int(clients.size()) >= kMaxClients || !peerIsUs(fd)) {
                ::close(fd);   // over the limit, or another user: refused
                continue;
            }
            configureFd(fd);
            Client c;
            c.fd = fd;
            c.out = greeting;
            clients.push_back(std::move(c));
        }
    }

    void readFrom(Client& c)
    {
        char buf[4096];
        for (;;) {
            const ssize_t n = ::recv(c.fd, buf, sizeof buf, 0);
            if (n > 0) {
                c.in.append(buf, static_cast<std::size_t>(n));
                if (c.in.size() > kMaxRequestBytes)
                    return;   // runLines() answers and closes
                continue;
            }
            if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                closeClient(c);   // the client hung up, or the connection broke
            return;
        }
    }

    void writeTo(Client& c)
    {
        while (!c.out.empty()) {
            const ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), kSendFlags);
            if (n > 0) {
                c.out.erase(0, static_cast<std::size_t>(n));
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
                return;   // the client is not reading yet; try next poll
            closeClient(c);
            return;
        }
        if (c.closeAfterFlush)
            closeClient(c);
    }
};

LocalCommandServer::LocalCommandServer() : d(std::make_unique<Impl>()) {}

LocalCommandServer::~LocalCommandServer()
{
    close();
}

bool LocalCommandServer::listen(const std::string& endpoint, const std::string& greeting,
                                std::string& error)
{
    close();
    sockaddr_un addr {};
    if (endpoint.empty() || endpoint.size() >= sizeof addr.sun_path) {
        error = "the socket path is empty or too long: " + endpoint;
        return false;
    }
    if (!ensurePrivateDir(parentDir(endpoint), error))
        return false;

    // Own the endpoint first. flock() is atomic and the system drops it
    // when the process ends, crash included, so this decides between two
    // programs starting together, with no check-then-act gap.
    const std::string lockPath = endpoint + ".lock";
    const int lockFd = ::open(lockPath.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    struct stat st {};
    if (lockFd < 0 || ::fstat(lockFd, &st) != 0 || !S_ISREG(st.st_mode)
        || st.st_uid != ::geteuid()) {
        error = "cannot use the lock file " + lockPath;
        if (lockFd >= 0)
            ::close(lockFd);
        return false;
    }
    if (::flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        error = "another HobbyCAD already accepts commands at " + endpoint;
        ::close(lockFd);
        return false;
    }

    // Holding the lock, any socket file here is a dead program's.
    if (::lstat(endpoint.c_str(), &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            error = endpoint + " exists and is not a socket";
            ::close(lockFd);
            return false;
        }
        ::unlink(endpoint.c_str());
    }

    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        error = std::string("cannot create a socket: ") + std::strerror(errno);
        return false;
    }
    configureFd(fd);
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, endpoint.c_str(), endpoint.size() + 1);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0
        || ::chmod(endpoint.c_str(), 0600) != 0 || ::listen(fd, 8) != 0) {
        error = "cannot listen at " + endpoint + ": " + std::strerror(errno);
        ::close(fd);
        ::unlink(endpoint.c_str());
        ::close(lockFd);
        return false;
    }
    d->listenFd = fd;
    d->lockFd = lockFd;
    d->endpoint = endpoint;
    d->greeting = greeting;
    return true;
}

void LocalCommandServer::close()
{
    for (auto& c : d->clients)
        d->closeClient(c);
    d->clients.clear();
    if (d->listenFd >= 0) {
        ::close(d->listenFd);
        d->listenFd = -1;
        ::unlink(d->endpoint.c_str());   // still holding the lock: it is ours
    }
    if (d->lockFd >= 0) {
        // The lock file stays: removing it would let a program that opened
        // it a moment earlier lock a file nobody else can find.
        ::close(d->lockFd);
        d->lockFd = -1;
    }
    d->endpoint.clear();
}

int LocalCommandServer::poll(const Handler& handler)
{
    if (d->listenFd < 0 || d->inPoll)
        return 0;
    d->inPoll = true;
    d->acceptAll();
    int handled = 0;
    // A handler cannot add clients (poll is not re-entered), so the vector
    // does not move under the loop.
    for (auto& c : d->clients) {
        if (c.dead)
            continue;
        d->readFrom(c);
        if (c.dead)
            continue;   // hung up: nobody to answer
        handled += runLines(c, handler);
        if (!c.out.empty() || c.closeAfterFlush)
            d->writeTo(c);
    }
    d->clients.erase(std::remove_if(d->clients.begin(), d->clients.end(),
                                    [](const Impl::Client& c) { return c.dead; }),
                     d->clients.end());
    d->inPoll = false;
    return handled;
}

// ---------------------------------------------------------------------
#else  // _WIN32

namespace {

std::wstring widen(const std::string& s)
{
    if (s.empty())
        return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(std::size_t(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w)
{
    if (w.empty())
        return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0,
                                        nullptr, nullptr);
    std::string s(std::size_t(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string lastError()
{
    return "error " + std::to_string(::GetLastError());
}

/// A security descriptor granting the current user, and nobody else,
/// access to the pipe. The default one lets every account read.
PSECURITY_DESCRIPTOR ownerOnlyDescriptor()
{
    HANDLE token = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token))
        return nullptr;
    DWORD size = 0;
    ::GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<unsigned char> buf(size);
    PSECURITY_DESCRIPTOR sd = nullptr;
    LPWSTR sidText = nullptr;
    if (::GetTokenInformation(token, TokenUser, buf.data(), size, &size)
        && ::ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid,
                                    &sidText)) {
        const std::wstring sddl = L"D:P(A;;GA;;;" + std::wstring(sidText) + L")";
        ::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
                                                               &sd, nullptr);
        ::LocalFree(sidText);
    }
    ::CloseHandle(token);
    return sd;
}

/// One overlapped operation in flight on a pipe.
struct Pending {
    OVERLAPPED ov {};
    bool active = false;
    Pending() { ov.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr); }
    ~Pending() { if (ov.hEvent) ::CloseHandle(ov.hEvent); }
    Pending(const Pending&) = delete;
    Pending& operator=(const Pending&) = delete;
    void reset()
    {
        HANDLE e = ov.hEvent;
        ov = OVERLAPPED {};
        ov.hEvent = e;
        ::ResetEvent(e);
    }
};

}  // namespace

std::string defaultCommandEndpoint()
{
    if (const char* forced = envValue("HOBBYCAD_COMMAND_ENDPOINT"))
        return forced;
    wchar_t user[257];
    DWORD len = 257;
    std::string name = ::GetUserNameW(user, &len) ? narrow(std::wstring(user, len ? len - 1 : 0))
                                                  : std::string("user");
    return "\\\\.\\pipe\\hobbycad-command-" + name;
}

struct LocalCommandServer::Impl {
    // Heap-allocated so the OVERLAPPED blocks and buffers never move while
    // the system writes into them.
    struct Client : Buffers {
        HANDLE pipe = INVALID_HANDLE_VALUE;
        Pending read;
        Pending write;
        char readBuf[4096];
        std::string writing;   ///< the chunk WriteFile was given
    };

    std::string endpoint;
    std::wstring wideEndpoint;
    std::string greeting;
    PSECURITY_DESCRIPTOR sd = nullptr;
    // The instance waiting for the next client.
    HANDLE waiting = INVALID_HANDLE_VALUE;
    Pending connect;
    std::vector<std::unique_ptr<Client>> clients;
    bool listening = false;
    bool inPoll = false;

    HANDLE createInstance(bool first)
    {
        SECURITY_ATTRIBUTES sa { sizeof sa, sd, FALSE };
        return ::CreateNamedPipeW(wideEndpoint.c_str(),
                                  PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED
                                      | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                  PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
                                      | PIPE_REJECT_REMOTE_CLIENTS,
                                  kMaxClients + 1, 65536, 65536, 0,
                                  sd ? &sa : nullptr);
    }

    /// Start waiting for a client on `waiting`. False when it failed.
    bool armConnect()
    {
        connect.reset();
        connect.active = false;
        if (::ConnectNamedPipe(waiting, &connect.ov)) {
            connect.active = true;   // completed at once: acceptAll() collects it
            return true;
        }
        const DWORD e = ::GetLastError();
        if (e == ERROR_IO_PENDING) {
            connect.active = true;
            return true;
        }
        if (e == ERROR_PIPE_CONNECTED) {
            ::SetEvent(connect.ov.hEvent);   // a client beat us to it
            connect.active = true;
            return true;
        }
        return false;
    }

    static void cancel(HANDLE h, Pending& p)
    {
        if (!p.active)
            return;
        DWORD n = 0;
        ::CancelIoEx(h, &p.ov);
        ::GetOverlappedResult(h, &p.ov, &n, TRUE);   // wait until the system lets go
        p.active = false;
    }

    void closeClient(Client& c)
    {
        if (c.pipe != INVALID_HANDLE_VALUE) {
            cancel(c.pipe, c.read);
            cancel(c.pipe, c.write);
            ::DisconnectNamedPipe(c.pipe);
            ::CloseHandle(c.pipe);
        }
        c.pipe = INVALID_HANDLE_VALUE;
        c.dead = true;
    }

    void acceptAll()
    {
        // Every instance in use (kMaxClients connected): try again now, a
        // client may have left since.
        if (waiting == INVALID_HANDLE_VALUE) {
            waiting = createInstance(false);
            if (waiting == INVALID_HANDLE_VALUE)
                return;
            if (!armConnect()) {
                ::CloseHandle(waiting);
                waiting = INVALID_HANDLE_VALUE;
                return;
            }
        }
        while (waiting != INVALID_HANDLE_VALUE && connect.active) {
            DWORD n = 0;
            if (!::GetOverlappedResult(waiting, &connect.ov, &n, FALSE)) {
                const DWORD e = ::GetLastError();
                if (e == ERROR_IO_INCOMPLETE)
                    return;
                if (e != ERROR_PIPE_CONNECTED) {
                    // The client went away before we noticed it; reuse the instance.
                    ::DisconnectNamedPipe(waiting);
                    if (!armConnect())
                        return;
                    continue;
                }
            }
            auto c = std::make_unique<Client>();
            c->pipe = waiting;
            c->out = greeting;
            clients.push_back(std::move(c));
            connect.active = false;
            waiting = createInstance(false);
            if (waiting == INVALID_HANDLE_VALUE)
                return;   // the limit: retried on the next poll
            if (!armConnect()) {
                ::CloseHandle(waiting);
                waiting = INVALID_HANDLE_VALUE;
                return;
            }
        }
    }

    void readFrom(Client& c)
    {
        for (;;) {
            DWORD n = 0;
            if (c.read.active) {
                if (!::GetOverlappedResult(c.pipe, &c.read.ov, &n, FALSE)) {
                    if (::GetLastError() != ERROR_IO_INCOMPLETE)
                        closeClient(c);   // broken pipe: the client hung up
                    return;
                }
                c.read.active = false;
                c.in.append(c.readBuf, n);
                if (c.in.size() > kMaxRequestBytes)
                    return;
            }
            c.read.reset();
            if (!::ReadFile(c.pipe, c.readBuf, sizeof c.readBuf, nullptr, &c.read.ov)
                && ::GetLastError() != ERROR_IO_PENDING) {
                closeClient(c);
                return;
            }
            c.read.active = true;   // completed at once or pending: collected above
        }
    }

    void writeTo(Client& c)
    {
        for (;;) {
            if (c.write.active) {
                DWORD n = 0;
                if (!::GetOverlappedResult(c.pipe, &c.write.ov, &n, FALSE)) {
                    if (::GetLastError() != ERROR_IO_INCOMPLETE)
                        closeClient(c);
                    return;   // still going: the client has not read yet
                }
                c.write.active = false;
                c.out.erase(0, n);
            }
            if (c.out.empty())
                break;
            c.writing = c.out.substr(0, 65536);
            c.write.reset();
            if (!::WriteFile(c.pipe, c.writing.data(), DWORD(c.writing.size()), nullptr,
                             &c.write.ov)
                && ::GetLastError() != ERROR_IO_PENDING) {
                closeClient(c);
                return;
            }
            c.write.active = true;
        }
        if (c.closeAfterFlush)
            closeClient(c);
    }
};

LocalCommandServer::LocalCommandServer() : d(std::make_unique<Impl>()) {}

LocalCommandServer::~LocalCommandServer()
{
    close();
}

bool LocalCommandServer::listen(const std::string& endpoint, const std::string& greeting,
                                std::string& error)
{
    close();
    d->endpoint = endpoint;
    d->wideEndpoint = widen(endpoint);
    d->greeting = greeting;
    d->sd = ownerOnlyDescriptor();
    if (!d->sd) {
        error = "cannot restrict the pipe to this user (" + lastError() + ")";
        close();
        return false;
    }
    d->waiting = d->createInstance(true);
    if (d->waiting == INVALID_HANDLE_VALUE) {
        error = ::GetLastError() == ERROR_ACCESS_DENIED
            ? "another HobbyCAD already accepts commands at " + endpoint
            : "cannot create " + endpoint + " (" + lastError() + ")";
        close();
        return false;
    }
    if (!d->armConnect()) {
        error = "cannot wait for clients on " + endpoint + " (" + lastError() + ")";
        close();
        return false;
    }
    d->listening = true;
    return true;
}

void LocalCommandServer::close()
{
    for (auto& c : d->clients)
        d->closeClient(*c);
    d->clients.clear();
    if (d->waiting != INVALID_HANDLE_VALUE) {
        Impl::cancel(d->waiting, d->connect);
        ::CloseHandle(d->waiting);
        d->waiting = INVALID_HANDLE_VALUE;
    }
    if (d->sd) {
        ::LocalFree(d->sd);
        d->sd = nullptr;
    }
    d->listening = false;
    d->endpoint.clear();
}

int LocalCommandServer::poll(const Handler& handler)
{
    if (!d->listening || d->inPoll)
        return 0;
    d->inPoll = true;
    d->acceptAll();
    int handled = 0;
    for (auto& c : d->clients) {
        if (c->dead)
            continue;
        d->readFrom(*c);
        if (c->dead)
            continue;   // hung up: nobody to answer
        handled += runLines(*c, handler);
        d->writeTo(*c);
    }
    d->clients.erase(std::remove_if(d->clients.begin(), d->clients.end(),
                                    [](const std::unique_ptr<Impl::Client>& c) {
                                        return c->dead;
                                    }),
                     d->clients.end());
    d->inPoll = false;
    return handled;
}

#endif  // _WIN32

bool LocalCommandServer::isListening() const
{
    return !d->endpoint.empty();
}

const std::string& LocalCommandServer::endpoint() const
{
    return d->endpoint;
}

int LocalCommandServer::clientCount() const
{
    return int(d->clients.size());
}

}  // namespace remote
}  // namespace hobbycad
