#!/usr/bin/env python3
"""Run bounded, read-only diagnostics over SSH.

The password is read only from IOT_HOME_SSH_PASSWORD and is never printed.
"""

from __future__ import annotations

import argparse
import os
import shlex
import socket
import sys
import time
from pathlib import Path

import paramiko


def collect(session, deadline: float) -> tuple[str, int | None, bool]:
    chunks: list[bytes] = []
    exit_status: int | None = None
    timed_out = False

    while True:
        while session.recv_ready():
            chunks.append(session.recv(65536))

        if session.exit_status_ready():
            exit_status = session.recv_exit_status()
            while session.recv_ready():
                chunks.append(session.recv(65536))
            break

        if time.monotonic() >= deadline:
            timed_out = True
            session.close()
            break

        time.sleep(0.1)

    return b"".join(chunks).decode("utf-8", errors="replace"), exit_status, timed_out


def open_session(client: paramiko.SSHClient, command: str, deadline: float):
    session = client.get_transport().open_session(timeout=max(1.0, deadline - time.monotonic()))
    session.settimeout(5)
    session.set_combine_stderr(True)
    session.exec_command(command)
    return session


def run_command(
    client: paramiko.SSHClient,
    label: str,
    command: str,
    timeout_seconds: int,
    raw_command: bool = False,
) -> int:
    wrapped = command if raw_command else f"timeout -k 2s {timeout_seconds}s bash -c {shlex.quote(command)}"
    deadline = time.monotonic() + timeout_seconds + 8
    print(f"\n===== {label} =====", flush=True)

    try:
        session = open_session(client, wrapped, deadline)
        output, status, timed_out = collect(session, deadline)
    except Exception as exc:
        print(f"ERROR={type(exc).__name__}: {exc}", flush=True)
        return 1

    print(output, end="" if output.endswith("\n") else "\n", flush=True)
    if timed_out:
        print(f"LOCAL_TIMEOUT_AFTER={timeout_seconds + 8}s", flush=True)
        return 124
    print(f"EXIT={status}", flush=True)
    return 0 if status == 0 else 1


def run_script(
    client: paramiko.SSHClient,
    label: str,
    path: Path,
    timeout_seconds: int,
) -> int:
    script = path.read_text(encoding="utf-8")
    command = f"timeout -k 2s {timeout_seconds}s bash -s"
    deadline = time.monotonic() + timeout_seconds + 8
    print(f"\n===== {label} =====", flush=True)

    try:
        session = open_session(client, command, deadline)
        session.sendall(script.encode("utf-8"))
        session.shutdown_write()
        output, status, timed_out = collect(session, deadline)
    except Exception as exc:
        print(f"ERROR={type(exc).__name__}: {exc}", flush=True)
        return 1

    print(output, end="" if output.endswith("\n") else "\n", flush=True)
    if timed_out:
        print(f"LOCAL_TIMEOUT_AFTER={timeout_seconds + 8}s", flush=True)
        return 124
    print(f"EXIT={status}", flush=True)
    return 0 if status == 0 else 1


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="8.163.110.27")
    parser.add_argument("--user", default="root")
    parser.add_argument("--script", type=Path)
    parser.add_argument("--command", action="append", default=[])
    parser.add_argument("--timeout", type=int, default=30)
    parser.add_argument("--script-timeout", type=int, default=180)
    parser.add_argument("--connect-timeout", type=int, default=30)
    parser.add_argument("--banner-timeout", type=int, default=60)
    parser.add_argument("--auth-timeout", type=int, default=120)
    parser.add_argument("--connect-attempts", type=int, default=3)
    parser.add_argument("--raw-command", action="store_true")
    parser.add_argument("--connect-only", action="store_true")
    return parser


def main() -> int:
    args = build_parser().parse_args()
    password = os.environ.get("IOT_HOME_SSH_PASSWORD")
    if not password:
        print("ERROR: IOT_HOME_SSH_PASSWORD is not set", file=sys.stderr)
        return 2
    if not args.connect_only and not args.script and not args.command:
        print("ERROR: provide --connect-only, --script, or --command", file=sys.stderr)
        return 2

    client = None
    for attempt in range(1, args.connect_attempts + 1):
        started = time.monotonic()
        sock = None
        try:
            print(f"SSH_CONNECT_ATTEMPT={attempt}", flush=True)
            print("SSH_TCP_CONNECT_START", flush=True)
            sock = socket.create_connection((args.host, 22), timeout=args.connect_timeout)
            sock.settimeout(args.banner_timeout)
            print(f"SSH_TCP_CONNECTED_SEC={time.monotonic() - started:.2f}", flush=True)

            transport = paramiko.Transport(sock)
            transport.banner_timeout = args.banner_timeout
            transport.auth_timeout = args.auth_timeout
            transport.start_client(timeout=args.banner_timeout)
            print(f"SSH_KEY_EXCHANGE_SEC={time.monotonic() - started:.2f}", flush=True)

            transport.auth_password(args.user, password)
            if not transport.is_authenticated():
                raise RuntimeError("SSH authentication did not complete")
            transport.set_keepalive(10)
            sock.settimeout(args.auth_timeout)
            print(f"SSH_AUTHENTICATED_SEC={time.monotonic() - started:.2f}", flush=True)

            client = paramiko.SSHClient()
            client._transport = transport
            break
        except Exception as exc:
            print(f"SSH_CONNECT_ERROR={type(exc).__name__}: {exc}", file=sys.stderr, flush=True)
            if sock is not None:
                sock.close()
            if attempt < args.connect_attempts:
                time.sleep(3)

    if client is None:
        return 1

    result = 0
    try:
        if args.script:
            result = max(
                result,
                run_script(client, f"SCRIPT {args.script}", args.script, args.script_timeout),
            )
        for index, command in enumerate(args.command, start=1):
            result = max(
                result,
                run_command(client, f"COMMAND {index}", command, args.timeout, args.raw_command),
            )
    finally:
        client.close()

    return result


if __name__ == "__main__":
    raise SystemExit(main())
