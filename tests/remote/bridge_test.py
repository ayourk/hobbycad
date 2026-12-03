#!/usr/bin/env python3
# =====================================================================
#  tests/remote/bridge_test.py — the MCP bridge against a stand-in HobbyCAD
#  SPDX-License-Identifier: GPL-3.0-only
# =====================================================================
#  Runs tools/mcp/hobbycad-mcp.py as an MCP client would (JSON-RPC over
#  its stdin and stdout) against a small endpoint speaking the command
#  access protocol, so the bridge is tested without a display. The real
#  server is tests/remote/server.cpp's subject; the two meet in the
#  manual end-to-end run described in docs/command_access.txt.
#
#  Usage:  bridge_test.py <repository root>     (Unix only)

import json
import os
import socket
import subprocess
import sys
import tempfile
import threading

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..")
BRIDGE = os.path.join(ROOT, "tools", "mcp", "hobbycad-mcp.py")
failures = 0


def check(ok, what):
    global failures
    print("  [%s] %s" % ("PASS" if ok else "FAIL", what))
    if not ok:
        failures += 1


class FakeHobbyCad:
    """Greets, then answers each request: 'fail ...' as an error, anything
    else echoed back as output."""

    def __init__(self, path, protocol=1, mode="honest"):
        self.path = path
        self.protocol = protocol
        self.mode = mode   # honest, wrong-id, deep: how a hostile endpoint lies
        self.listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        if os.path.exists(path):
            os.unlink(path)
        self.listener.bind(path)
        self.listener.listen(4)
        self.conns = []
        self.commands = []
        self.verbose = []
        threading.Thread(target=self.accept_loop, daemon=True).start()

    def accept_loop(self):
        while True:
            try:
                conn, _ = self.listener.accept()
            except OSError:
                return
            self.conns.append(conn)
            threading.Thread(target=self.serve, args=(conn,), daemon=True).start()

    def serve(self, conn):
        try:
            conn.sendall((json.dumps({"hobbycad": "fake", "protocol": self.protocol})
                          + "\n").encode())
            stream = conn.makefile("rb")
            for line in stream:
                req = json.loads(line)
                cmd = req["command"]
                self.commands.append(cmd)
                if self.mode == "wrong-id":
                    conn.sendall((json.dumps({"id": req["id"] + 1, "ok": True,
                                              "output": "forged", "error": ""}) + "\n").encode())
                    continue
                if self.mode == "deep":
                    conn.sendall(("[" * 100000 + "]" * 100000 + "\n").encode())
                    continue
                self.verbose.append(req.get("verbose") is True)
                if cmd.startswith("fail"):
                    reply = {"id": req["id"], "ok": False, "output": "", "error": "Error: " + cmd}
                else:
                    reply = {"id": req["id"], "ok": True, "output": "ran: " + cmd, "error": ""}
                if req.get("verbose") is True:
                    reply["state"] = {"mode": "reduced", "viewport": "off"}
                    if cmd.startswith("fail"):
                        reply["hints"] = ["This window is in Reduced Mode."]
                conn.sendall((json.dumps(reply) + "\n").encode())
        except (OSError, ValueError):
            pass

    def stop(self):
        self.listener.close()
        for c in self.conns:
            try:
                c.shutdown(socket.SHUT_RDWR)
                c.close()
            except OSError:
                pass
        if os.path.exists(self.path):
            os.unlink(self.path)


class Bridge:
    def __init__(self, endpoint):
        env = dict(os.environ, HOBBYCAD_COMMAND_ENDPOINT=endpoint)
        self.proc = subprocess.Popen([sys.executable, BRIDGE, "--timeout", "10"],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     env=env, text=True)
        self.next_id = 1

    def send(self, msg):
        self.proc.stdin.write(json.dumps(msg) + "\n")
        self.proc.stdin.flush()

    def request(self, method, params=None):
        msg_id = self.next_id
        self.next_id += 1
        self.send({"jsonrpc": "2.0", "id": msg_id, "method": method, "params": params or {}})
        response = json.loads(self.proc.stdout.readline())
        return response if response.get("id") == msg_id else {"wrong-id": response}

    def call(self, name, arguments=None):
        return self.request("tools/call", {"name": name, "arguments": arguments or {}})

    def close(self):
        self.proc.stdin.close()
        self.proc.wait(timeout=10)


def text_of(response):
    try:
        return response["result"]["content"][0]["text"]
    except (KeyError, IndexError, TypeError):
        return ""


def is_error(response):
    return bool(response.get("result", {}).get("isError"))


def main():
    print("MCP bridge tests")
    tmp = tempfile.mkdtemp(prefix="hc-bridge-")
    path = os.path.join(tmp, "command.sock")
    fake = FakeHobbyCad(path)
    bridge = Bridge(path)

    init = bridge.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                         "clientInfo": {"name": "test", "version": "0"}})
    check(init.get("result", {}).get("protocolVersion") == "2025-06-18"
          and "tools" in init["result"]["capabilities"],
          "initialize answers with the client's protocol version and offers tools")
    bridge.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
    check(bridge.request("ping").get("result") == {},
          "a notification gets no answer: the next answer is the ping's")

    names = [t["name"] for t in bridge.request("tools/list")["result"]["tools"]]
    check(names == ["hobbycad_run", "hobbycad_status"], "two tools: run and status")

    status = bridge.call("hobbycad_status")
    check(not is_error(status) and "accepting commands" in text_of(status),
          "status reports HobbyCAD as reachable")
    check("mode: reduced" in text_of(status) and "viewport: off" in text_of(status),
          "and the state of its window")

    ran = bridge.call("hobbycad_run", {"command": "line 0,0 10,0"})
    check(not is_error(ran) and text_of(ran) == "ran: line 0,0 10,0",
          "a command runs and its output comes back")
    check(all(fake.verbose), "the bridge asks for verbose replies")
    check("state" not in text_of(ran) and "Hints" not in text_of(ran),
          "a success carries no state: the agent pays for detail only when it helps")
    failed = bridge.call("hobbycad_run", {"command": "fail now"})
    check(is_error(failed) and "Error: fail now" in text_of(failed),
          "a command's error is a tool error carrying its text")
    check("Hints:\n- This window is in Reduced Mode." in text_of(failed)
          and "mode: reduced" in text_of(failed),
          "a failure carries the hints and the window's state")
    two = bridge.call("hobbycad_run", {"command": "save\nexit"})
    check(is_error(two) and "save" not in fake.commands,
          "two lines in one call are refused before reaching HobbyCAD")
    check(bridge.call("nonexistent").get("error", {}).get("code") == -32602,
          "an unknown tool is a JSON-RPC error")

    # HobbyCAD restarted: the old connection is dead, the endpoint is new.
    fake.stop()
    fake = FakeHobbyCad(path)
    again = bridge.call("hobbycad_run", {"command": "zoom 50"})
    check(not is_error(again) and text_of(again) == "ran: zoom 50",
          "after HobbyCAD restarts the bridge reconnects")
    check(fake.commands.count("zoom 50") == 1, "and the command ran once, not twice")

    fake.stop()
    gone = bridge.call("hobbycad_run", {"command": "help"})
    check(is_error(gone) and "Allow other programs to run commands" in text_of(gone),
          "with HobbyCAD gone, the error says how to turn command access on")

    fake = FakeHobbyCad(path, protocol=99)
    mismatch = bridge.call("hobbycad_status")
    check(is_error(mismatch) and "protocol" in text_of(mismatch),
          "a protocol it does not speak is refused")
    fake.stop()

    # A hostile endpoint: replies that lie are dropped, never passed on.
    fake = FakeHobbyCad(path, mode="wrong-id")
    forged = bridge.call("hobbycad_run", {"command": "help"})
    check(is_error(forged) and "forged" not in text_of(forged),
          "a reply for another request is refused, not passed on")
    fake.stop()
    fake = FakeHobbyCad(path, mode="deep")
    deep = bridge.call("hobbycad_run", {"command": "help"})
    check(is_error(deep), "a reply nested a hundred thousand deep is refused, not crashed on")
    fake.stop()

    # An endpoint in a directory others can enter may be anyone's.
    open_dir = os.path.join(tmp, "open")
    os.mkdir(open_dir, 0o755)
    os.chmod(open_dir, 0o755)
    open_path = os.path.join(open_dir, "command.sock")
    squatter = FakeHobbyCad(open_path)
    other = Bridge(open_path)
    other.request("initialize", {"protocolVersion": "2025-06-18"})
    refused = other.call("hobbycad_run", {"command": "help"})
    check(is_error(refused) and "private" in text_of(refused) and not squatter.commands,
          "a socket in a directory open to others is not connected to")
    other.close()
    squatter.stop()
    os.rmdir(open_dir)

    # Hostile MCP input: wrong types must not crash the bridge.
    fake = FakeHobbyCad(path)
    ctrl = bridge.call("hobbycad_run", {"command": "help\u001b[2J"})
    check(is_error(ctrl) and "help\u001b[2J" not in fake.commands,
          "a control character in a command is refused before reaching HobbyCAD")
    weird = bridge.request("tools/call", ["not", "an", "object"])
    check("error" in weird or is_error(weird), "params that are not an object do not crash it")
    weird_args = bridge.call("hobbycad_run", "a string, not arguments")
    check(is_error(weird_args), "arguments that are not an object are refused")
    bridge.send({"jsonrpc": "2.0", "id": 999, "method": "tools/list",
                 "params": {"x": [[[[[[[[[[[[1]]]]]]]]]]]]}})
    nested = json.loads(bridge.proc.stdout.readline())
    check(nested.get("error", {}).get("code") == -32700 or "result" in nested,
          "deeply nested MCP input is answered, not crashed on")
    check(not is_error(bridge.call("hobbycad_status")), "and the bridge still works after all that")
    fake.stop()

    bridge.close()
    check(bridge.proc.returncode == 0, "the bridge exits cleanly when its input ends")
    os.rmdir(tmp)
    print("FAILURES" if failures else "ALL PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
