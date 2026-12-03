#!/usr/bin/env python3
# =====================================================================
#  tools/mcp/hobbycad-mcp.py — MCP server for a running HobbyCAD
#  SPDX-License-Identifier: GPL-3.0-only
#  Part of HobbyCAD (ayourk/hobbycad)
# =====================================================================
#
#  Lets an MCP client (Claude Code, Claude Desktop, any other) run
#  HobbyCAD commands in the HobbyCAD window that is already open, the
#  same commands a person types at its command prompt. Each command also
#  appears in that window's Terminal panel, marked as remote.
#
#  HobbyCAD must allow it first: View > Preferences > General, "Allow
#  other programs to run commands". Off by default.
#
#  Speaks MCP over stdio (JSON-RPC, one message per line) and HobbyCAD's
#  command access protocol over HobbyCAD's local endpoint
#  (docs/command_access.txt). Python 3.8 or newer, standard library only.
#
#  Register it, for example with Claude Code:
#      claude mcp add hobbycad -- python3 /path/to/hobbycad-mcp.py
#
#  Usage:  hobbycad-mcp.py [--endpoint PATH] [--timeout SECONDS]
# =====================================================================

import argparse
import getpass
import json
import os
import socket
import stat
import struct
import sys

SERVER_VERSION = "1.0"
COMMAND_PROTOCOL = 1
MCP_VERSIONS = ["2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"]

# Every input is treated as hostile: HobbyCAD's endpoint could be another
# program's, and MCP input could be anything. Matches the C++ limits
# (hobbycad/remote/command_protocol.h) where they meet.
MAX_COMMAND_CHARS = 16 * 1024
MAX_REPLY_BYTES = 16 * 1024 * 1024
MAX_JSON_DEPTH = 8

ENABLE_HINT = ("Start HobbyCAD and turn on View > Preferences > General > "
               "\"Allow other programs to run commands\".")


def default_endpoint():
    """The same rule as hobbycad::remote::defaultCommandEndpoint()."""
    forced = os.environ.get("HOBBYCAD_COMMAND_ENDPOINT")
    if forced:
        return forced
    if os.name == "nt":
        return r"\\.\pipe\hobbycad-command-" + getpass.getuser()
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if runtime and runtime.startswith("/"):
        return runtime + "/hobbycad/command.sock"
    tmp = os.environ.get("TMPDIR")
    if sys.platform == "darwin" and tmp and tmp.startswith("/"):
        return tmp.rstrip("/") + "/hobbycad/command.sock"
    return "/tmp/hobbycad-%d/command.sock" % os.geteuid()


class NotReachable(Exception):
    pass


def json_depth(text):
    """Nesting depth, strings skipped: refuse deep JSON before parsing it."""
    depth = deepest = 0
    in_string = escaped = False
    for ch in text:
        if in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
        elif ch == '"':
            in_string = True
        elif ch in "{[":
            depth += 1
            deepest = max(deepest, depth)
        elif ch in "}]":
            depth -= 1
    return deepest


def loads_bounded(text):
    """json.loads for untrusted text; ValueError for anything unusable."""
    if json_depth(text) > MAX_JSON_DEPTH:
        raise ValueError("nested too deeply")
    try:
        return json.loads(text)
    except RecursionError:
        raise ValueError("nested too deeply")


def check_unix_endpoint(path):
    """The socket and its directory must be this user's, and the directory
    closed to everyone else, as HobbyCAD makes them. Anything else may be
    another program waiting to be sent commands, so it is not trusted."""
    uid = os.geteuid()
    directory = os.path.dirname(path) or "."
    d = os.lstat(directory)
    if not stat.S_ISDIR(d.st_mode) or d.st_uid != uid or d.st_mode & 0o077:
        raise NotReachable("%s is not a private directory of yours, so the bridge "
                           "will not connect there." % directory)
    st = os.lstat(path)
    if not stat.S_ISSOCK(st.st_mode) or st.st_uid != uid:
        raise NotReachable("%s is not your socket, so the bridge will not connect "
                           "to it." % path)


def check_unix_peer(sock):
    """Linux: the process answering runs as this user."""
    if not hasattr(socket, "SO_PEERCRED"):
        return
    creds = sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, struct.calcsize("3i"))
    _pid, uid, _gid = struct.unpack("3i", creds)
    if uid != os.geteuid():
        raise NotReachable("The program at %s runs as another user; refused." % sock.getpeername())


def open_windows_pipe(path):
    """Open the pipe allowing the server only to IDENTIFY this client
    (SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION). A plain open lets the
    server impersonate the client's account, which a squatter on the pipe
    name could use; the owner check below then refuses such a server."""
    import ctypes
    import msvcrt
    from ctypes import wintypes as wt
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.c_void_p,
                                wt.DWORD, wt.DWORD, wt.HANDLE]
    k32.CreateFileW.restype = wt.HANDLE
    generic_rw = 0x80000000 | 0x40000000          # GENERIC_READ | GENERIC_WRITE
    sqos = 0x00100000 | 0x00010000                # SQOS_PRESENT | IDENTIFICATION
    handle = k32.CreateFileW(path, generic_rw, 0, None, 3, sqos, None)   # OPEN_EXISTING
    if handle in (None, ctypes.c_void_p(-1).value):
        raise ctypes.WinError(ctypes.get_last_error())
    fd = msvcrt.open_osfhandle(handle, os.O_RDWR | getattr(os, "O_BINARY", 0))
    return os.fdopen(fd, "r+b", buffering=0)


def check_windows_pipe_owner(stream):
    """Windows: the process serving the pipe runs as this user. Pipe names
    are not private, so another account could have created this one."""
    import ctypes
    import msvcrt
    from ctypes import wintypes as wt
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    adv = ctypes.WinDLL("advapi32", use_last_error=True)
    k32.GetNamedPipeServerProcessId.argtypes = [wt.HANDLE, ctypes.POINTER(wt.ULONG)]
    k32.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
    k32.OpenProcess.restype = wt.HANDLE
    k32.GetCurrentProcess.restype = wt.HANDLE
    k32.CloseHandle.argtypes = [wt.HANDLE]
    k32.LocalFree.argtypes = [wt.HLOCAL]
    adv.OpenProcessToken.argtypes = [wt.HANDLE, wt.DWORD, ctypes.POINTER(wt.HANDLE)]
    adv.GetTokenInformation.argtypes = [wt.HANDLE, ctypes.c_int, ctypes.c_void_p,
                                        wt.DWORD, ctypes.POINTER(wt.DWORD)]
    adv.ConvertSidToStringSidW.argtypes = [ctypes.c_void_p, ctypes.POINTER(wt.LPWSTR)]

    def user_sid(process):
        token = wt.HANDLE()
        if not adv.OpenProcessToken(process, 0x0008, ctypes.byref(token)):   # TOKEN_QUERY
            return None
        try:
            size = wt.DWORD()
            adv.GetTokenInformation(token, 1, None, 0, ctypes.byref(size))  # TokenUser
            buf = ctypes.create_string_buffer(size.value)
            if not adv.GetTokenInformation(token, 1, buf, size, ctypes.byref(size)):
                return None
            sid = ctypes.cast(buf, ctypes.POINTER(ctypes.c_void_p))[0]
            text = wt.LPWSTR()
            if not adv.ConvertSidToStringSidW(sid, ctypes.byref(text)):
                return None
            value = text.value
            k32.LocalFree(ctypes.cast(text, wt.HLOCAL))
            return value
        finally:
            k32.CloseHandle(token)

    pid = wt.ULONG()
    handle = wt.HANDLE(msvcrt.get_osfhandle(stream.fileno()))
    if not k32.GetNamedPipeServerProcessId(handle, ctypes.byref(pid)):
        raise NotReachable("Cannot tell which program serves the pipe; refused.")
    process = k32.OpenProcess(0x1000, False, pid.value)   # QUERY_LIMITED_INFORMATION
    if not process:
        raise NotReachable("Cannot inspect the program serving the pipe; refused.")
    try:
        theirs = user_sid(process)
    finally:
        k32.CloseHandle(process)
    mine = user_sid(k32.GetCurrentProcess())
    if not theirs or theirs != mine:
        raise NotReachable("The program serving the pipe runs as another user; refused.")


class HobbyCad:
    """One connection to HobbyCAD's command endpoint, opened on first use
    and reopened once if HobbyCAD was restarted in between."""

    def __init__(self, endpoint, timeout):
        self.endpoint = endpoint
        self.timeout = timeout
        self.stream = None
        self.sock = None
        self.version = None
        self.next_id = 1

    def close(self):
        for thing in (self.stream, self.sock):
            try:
                if thing is not None:
                    thing.close()
            except OSError:
                pass
        self.stream = self.sock = None

    def connect(self):
        self.close()
        try:
            if os.name == "nt":
                self.stream = open_windows_pipe(self.endpoint)
                check_windows_pipe_owner(self.stream)
            else:
                check_unix_endpoint(self.endpoint)
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.settimeout(self.timeout)
                self.sock.connect(self.endpoint)
                check_unix_peer(self.sock)
                self.stream = self.sock.makefile("rwb", buffering=0)
        except NotReachable:
            self.close()
            raise
        except OSError as e:
            self.close()
            raise NotReachable("HobbyCAD is not accepting commands at %s (%s). %s"
                               % (self.endpoint, e.strerror or e, ENABLE_HINT))
        greeting = self.read_message()
        if not isinstance(greeting.get("protocol"), int) or isinstance(greeting.get("protocol"), bool) \
                or greeting.get("protocol") != COMMAND_PROTOCOL:
            self.close()
            raise NotReachable("HobbyCAD speaks command protocol %r; this bridge "
                               "speaks %d." % (greeting.get("protocol"), COMMAND_PROTOCOL))
        version = greeting.get("hobbycad")
        self.version = version if isinstance(version, str) else "?"

    def read_message(self):
        """One line from HobbyCAD as a JSON object. Too long, too deep, or
        not an object: the connection is dropped, never half-trusted."""
        line = self.stream.readline(MAX_REPLY_BYTES + 1)
        if len(line) > MAX_REPLY_BYTES:
            self.close()
            raise NotReachable("HobbyCAD's reply was longer than %d bytes; dropped."
                               % MAX_REPLY_BYTES)
        if not line.endswith(b"\n"):
            self.close()
            raise NotReachable("HobbyCAD closed the connection. " + ENABLE_HINT)
        try:
            message = loads_bounded(line.decode("utf-8", "replace"))
        except ValueError:
            self.close()
            raise NotReachable("HobbyCAD sent something that is not a reply; dropped.")
        if not isinstance(message, dict):
            self.close()
            raise NotReachable("HobbyCAD sent something that is not a reply; dropped.")
        return message

    def run(self, command):
        """Send one command and return its reply. A connection left over
        from before HobbyCAD restarted fails on first use; that one case
        is retried on a fresh connection. A timeout is never retried: the
        command may still be running, and must not run twice."""
        retried = False
        while True:
            fresh = self.stream is None
            if fresh:
                self.connect()   # NotReachable: nothing to retry
            request_id = self.next_id
            self.next_id += 1
            try:
                # Verbose: the reply also says what state the window is in
                # and, after a failure, why and what to do. Only the reply
                # grows; the person's panel shows what it always shows.
                payload = json.dumps({"id": request_id, "command": command,
                                      "verbose": True}) + "\n"
                self.stream.write(payload.encode("utf-8"))
                reply = self.read_message()
                # One request is in flight at a time, so any other id means
                # the stream is out of step: drop it rather than guess.
                if reply.get("id") != request_id or not isinstance(reply.get("ok"), bool):
                    self.close()
                    raise NotReachable("HobbyCAD's reply did not match the request; "
                                       "the connection was dropped.")
                return reply
            except socket.timeout:
                self.close()
                raise NotReachable("HobbyCAD gave no reply within %g seconds; the "
                                   "command may still be running." % self.timeout)
            except (NotReachable, OSError, ValueError) as e:
                self.close()
                if fresh or retried:
                    raise e if isinstance(e, NotReachable) else NotReachable(str(e))
                retried = True


TOOLS = [
    {
        "name": "hobbycad_run",
        "description": (
            "Run one command line in the HobbyCAD window that is open, exactly as "
            "typed at its command prompt, and return what it printed. 'help' lists "
            "the commands and 'help <command>' explains one. Changes are made to the "
            "open project and appear in the window; use 'undo' to take one back."),
        "inputSchema": {
            "type": "object",
            "properties": {
                "command": {"type": "string",
                            "description": "One command line, for example "
                                           "'create sketch XY' or 'line 0,0 50,0'."},
            },
            "required": ["command"],
        },
    },
    {
        "name": "hobbycad_status",
        "description": "Whether HobbyCAD is open and accepting commands, and the state "
                       "of its window: Full or Reduced Mode, whether a 3D viewport and "
                       "which renderer, whether a sketch is open, the project and "
                       "whether it has unsaved changes.",
        "inputSchema": {"type": "object", "properties": {}},
    },
]


def text_result(text, is_error=False):
    return {"content": [{"type": "text", "text": text}], "isError": is_error}


def describe(reply, with_state):
    """A reply as text for the agent: output, error, hints, and the
    window's state when it helps (a failure, or a status request)."""
    parts = [p for p in (reply.get("output"), reply.get("error")) if isinstance(p, str) and p]
    hints = [h for h in reply.get("hints") or [] if isinstance(h, str)] \
        if isinstance(reply.get("hints"), list) else []
    if hints:
        parts.append("Hints:\n" + "\n".join("- " + h for h in hints))
    state = reply.get("state")
    if with_state and isinstance(state, dict):
        pairs = ["%s: %s" % (k, v) for k, v in state.items()
                 if isinstance(k, str) and isinstance(v, str)]
        if pairs:
            parts.append("HobbyCAD state:\n" + "\n".join("  " + p for p in pairs))
    return "\n".join(parts) if parts else "(no output)"


def call_tool(hc, name, args):
    if name == "hobbycad_run":
        command = args.get("command") if isinstance(args, dict) else None
        if not isinstance(command, str) or not command.strip():
            return text_result("hobbycad_run needs a non-empty \"command\".", True)
        if "\n" in command or "\r" in command:
            return text_result("Send one command line per call.", True)
        if len(command) > MAX_COMMAND_CHARS:
            return text_result("The command is too long.", True)
        if any((ord(c) < 0x20 and c != "\t") or ord(c) == 0x7F for c in command):
            return text_result("The command holds a control character.", True)
        try:
            reply = hc.run(command)
        except NotReachable as e:
            return text_result(str(e), True)
        ok = bool(reply.get("ok"))
        return text_result(describe(reply, with_state=not ok), not ok)
    if name == "hobbycad_status":
        try:
            reply = hc.run("version")
        except NotReachable as e:
            return text_result(str(e), True)
        state = describe({"state": reply.get("state")}, with_state=True)
        return text_result("HobbyCAD %s is accepting commands at %s.\n%s"
                           % (hc.version, hc.endpoint, state if state != "(no output)" else ""))
    return None


def handle(hc, msg):
    """One JSON-RPC message in; the response, or None for a notification."""
    method = msg.get("method")
    msg_id = msg.get("id")
    params = msg.get("params")
    if not isinstance(params, dict):
        params = {}

    def ok(result):
        return {"jsonrpc": "2.0", "id": msg_id, "result": result}

    def fail(code, message):
        return {"jsonrpc": "2.0", "id": msg_id, "error": {"code": code, "message": message}}

    if msg_id is None:
        return None   # notifications (initialized, cancelled) need no answer
    if method == "initialize":
        asked = params.get("protocolVersion")
        return ok({
            "protocolVersion": asked if asked in MCP_VERSIONS else MCP_VERSIONS[0],
            "capabilities": {"tools": {}},
            "serverInfo": {"name": "hobbycad", "version": SERVER_VERSION},
            "instructions": (
                "Drives the HobbyCAD window that is open through its command line. "
                "Run 'help' first to see the commands. " + ENABLE_HINT),
        })
    if method == "ping":
        return ok({})
    if method == "tools/list":
        return ok({"tools": TOOLS})
    if method == "tools/call":
        result = call_tool(hc, params.get("name"), params.get("arguments"))
        if result is None:
            return fail(-32602, "unknown tool: %r" % params.get("name"))
        return ok(result)
    return fail(-32601, "method not found: %r" % method)


def main():
    parser = argparse.ArgumentParser(description="MCP server for a running HobbyCAD")
    parser.add_argument("--endpoint", default=None,
                        help="HobbyCAD's command endpoint (default: as HobbyCAD computes it)")
    parser.add_argument("--timeout", type=float, default=300.0,
                        help="seconds to wait for one command (default 300)")
    opts = parser.parse_args()
    hc = HobbyCad(opts.endpoint or default_endpoint(), opts.timeout)

    for raw in sys.stdin:
        raw = raw.strip()
        if not raw:
            continue
        try:
            msg = loads_bounded(raw)
        except ValueError:
            response = {"jsonrpc": "2.0", "id": None,
                        "error": {"code": -32700, "message": "parse error"}}
        else:
            response = handle(hc, msg) if isinstance(msg, dict) else None
        if response is not None:
            sys.stdout.write(json.dumps(response) + "\n")
            sys.stdout.flush()
    hc.close()


if __name__ == "__main__":
    main()
