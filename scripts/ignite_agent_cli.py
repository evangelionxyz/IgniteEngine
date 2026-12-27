#!/usr/bin/env python3
"""
Lightweight CLI client for connecting to running Ignite Editor / Runtime instances
via AgentController's auto-connect loopback TCP JSON-line server.

Usage:
  python scripts/ignite_agent_cli.py sessions
  python scripts/ignite_agent_cli.py ping [--port 19470 | --pid 1234 | --target editor_rs]
  python scripts/ignite_agent_cli.py status
  python scripts/ignite_agent_cli.py send '{"command":"get_status"}'
  python scripts/ignite_agent_cli.py exec commands.json
"""

from __future__ import annotations

import argparse
import json
import socket
import sys
import tempfile
from pathlib import Path
from typing import Any


SESSION_DIR = Path(tempfile.gettempdir()) / "ignite_agent"


def discover_sessions(probe: bool = True) -> list[dict[str, Any]]:
    sessions: list[dict[str, Any]] = []
    if not SESSION_DIR.exists():
        return sessions
    for p in sorted(SESSION_DIR.glob("session_*.json")):
        try:
            data = json.loads(p.read_text(encoding="utf-8"))
            data["manifest"] = str(p)
            if probe:
                host = data.get("host", "127.0.0.1")
                port = int(data.get("port", 0))
                try:
                    with socket.create_connection((host, port), timeout=0.35) as sock:
                        sock.settimeout(0.5)
                        sock.sendall(b'{"command":"ping"}\n')
                        data["reachable"] = bool(sock.recv(4096))
                except OSError:
                    data["reachable"] = False
            sessions.append(data)
        except Exception:
            continue
    return sessions


def resolve_endpoint(port: int | None, pid: int | None, target: str | None) -> tuple[str, int]:
    if port is not None:
        return ("127.0.0.1", port)
    if pid is not None:
        manifest = SESSION_DIR / f"session_{pid}.json"
        if manifest.exists():
            data = json.loads(manifest.read_text(encoding="utf-8"))
            return (data.get("host", "127.0.0.1"), int(data["port"]))
    for s in reversed(discover_sessions(probe=True)):
        if s.get("reachable") and (not target or s.get("target") == target):
            return (s.get("host", "127.0.0.1"), int(s["port"]))
    latest = SESSION_DIR / "latest.json"
    if latest.exists():
        data = json.loads(latest.read_text(encoding="utf-8"))
        if not target or data.get("target") == target:
            return (data.get("host", "127.0.0.1"), int(data["port"]))
    raise RuntimeError("No reachable Ignite AgentController session found in " + str(SESSION_DIR))


def send_json(host: str, port: int, payload: dict[str, Any], timeout: float = 30.0) -> dict[str, Any]:
    raw = (json.dumps(payload) + "\n").encode("utf-8")
    with socket.create_connection((host, port), timeout=min(5.0, timeout)) as sock:
        sock.settimeout(timeout)
        sock.sendall(raw)
        buf = b""
        while b"\n" not in buf:
            chunk = sock.recv(65536)
            if not chunk:
                break
            buf += chunk
    if not buf:
        raise RuntimeError("Connection closed with empty response")
    return json.loads(buf.split(b"\n", 1)[0].decode("utf-8"))


def main() -> int:
    parser = argparse.ArgumentParser(description="Ignite AgentController TCP CLI")
    parser.add_argument("--port", type=int, default=None)
    parser.add_argument("--pid", type=int, default=None)
    parser.add_argument("--target", type=str, default=None)
    parser.add_argument("--timeout", type=float, default=30.0)

    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("sessions")
    sub.add_parser("ping")
    sub.add_parser("status")
    p_send = sub.add_parser("send")
    p_send.add_argument("json_payload")
    p_exec = sub.add_parser("exec")
    p_exec.add_argument("script_path")

    args = parser.parse_args()
    if args.action == "sessions":
        print(json.dumps(discover_sessions(probe=True), indent=2))
        return 0

    host, port = resolve_endpoint(args.port, args.pid, args.target)
    if args.action == "ping":
        res = send_json(host, port, {"command": "ping"}, args.timeout)
        print(json.dumps(res, indent=2))
        return 0 if res.get("ok") else 1
    if args.action == "status":
        res = send_json(host, port, {"command": "get_status"}, args.timeout)
        print(json.dumps(res, indent=2))
        return 0 if res.get("ok") else 1
    if args.action == "send":
        payload = json.loads(args.json_payload)
        res = send_json(host, port, payload, args.timeout)
        print(json.dumps(res, indent=2))
        return 0 if res.get("ok") else 1
    if args.action == "exec":
        script = json.loads(Path(args.script_path).read_text(encoding="utf-8"))
        cmds = script if isinstance(script, list) else script.get("commands", [script])
        results = []
        ok_all = True
        for cmd in cmds:
            res = send_json(host, port, cmd, args.timeout)
            results.append(res)
            if not res.get("ok"):
                ok_all = False
        print(json.dumps({"ok": ok_all, "results": results}, indent=2))
        return 0 if ok_all else 1
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
