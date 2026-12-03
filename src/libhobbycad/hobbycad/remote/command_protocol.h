// =====================================================================
//  src/libhobbycad/hobbycad/remote/command_protocol.h — command access messages
// =====================================================================
//
//  What another program sends to a running HobbyCAD, and what it gets
//  back, independent of how the bytes travel. The local transport
//  (local_command_server.h) carries these as one JSON object per line; a
//  web front end could carry the same objects over a WebSocket, so the
//  messages are defined here once rather than by each transport.
//
//  A request names one command line, exactly as a person would type it
//  at the command prompt:
//
//      {"id": 7, "command": "create sketch XY"}
//
//  and its reply echoes the id:
//
//      {"id": 7, "ok": true, "output": "...", "error": ""}
//
//  `ok` is false when the command reported an error; `output` and `error`
//  are the text the command printed.
//
//  Verbose: a request may add "verbose": true. Its reply then also
//  carries "state" (an object of short strings: which mode the window is
//  in and why, whether there is a 3D viewport, what renders it, whether a
//  sketch is open, the project) and "hints" (sentences naming the likely
//  cause of a failure and its remedy). That is for a program, an AI agent
//  above all, which cannot see the window; the person at the window sees
//  only what they always see, so the panel never grows wordier. Both
//  members are left out when empty, and a client that does not know them
//  ignores them, so they need no new protocol version. On connecting, a client first
//  receives a greeting (encodeGreeting) naming the program and the
//  protocol version, so it can refuse a version it does not speak.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_REMOTE_COMMAND_PROTOCOL_H
#define HOBBYCAD_REMOTE_COMMAND_PROTOCOL_H

#include "../core.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace hobbycad {
namespace remote {

/// Raised when a change would break an existing client.
constexpr int kProtocolVersion = 1;

/// Every input is treated as hostile: these bound what a request may be.
/// No command line comes near them.
constexpr std::size_t kMaxCommandBytes = 16 * 1024;
constexpr int kMaxJsonDepth = 4;

/// One command to run.
struct CommandRequest {
    /// The request's id as JSON text (a number or a quoted string), echoed
    /// unchanged in the reply; "null" when the request carried none.
    std::string idJson = "null";
    /// One command line, without a line break.
    std::string command;
    /// Ask for state and hints in the reply (see above).
    bool verbose = false;
};

/// What running it produced.
struct CommandReply {
    std::string idJson = "null";
    bool        ok = true;
    std::string output;
    std::string error;
    /// Verbose replies only: (name, value) pairs, in order.
    std::vector<std::pair<std::string, std::string>> state;
    /// Verbose replies only: likely causes and remedies, one per entry.
    std::vector<std::string> hints;
};

/// Parse one request line. False, with `error` saying why, when the line
/// is not a JSON object with a string "command"; is nested deeper than
/// kMaxJsonDepth (checked before parsing, so no parser recursion is ever
/// at stake); or the command is longer than kMaxCommandBytes or holds a
/// control character, a line break included (one request is one command
/// line, and nothing typed at a prompt contains a NUL or an escape).
HOBBYCAD_EXPORT bool parseRequest(const std::string& line, CommandRequest& out,
                                  std::string& error);

/// One line of JSON, ending in '\n'.
HOBBYCAD_EXPORT std::string encodeRequest(const CommandRequest& request);
HOBBYCAD_EXPORT std::string encodeReply(const CommandReply& reply);

/// Parse one reply line; false with `error` when it is not one.
HOBBYCAD_EXPORT bool parseReply(const std::string& line, CommandReply& out,
                                std::string& error);

/// The first line a server sends: {"hobbycad": <version>, "protocol": N}.
HOBBYCAD_EXPORT std::string encodeGreeting(const std::string& programVersion);

}  // namespace remote
}  // namespace hobbycad

#endif  // HOBBYCAD_REMOTE_COMMAND_PROTOCOL_H
