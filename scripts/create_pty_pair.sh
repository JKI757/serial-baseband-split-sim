#!/usr/bin/env bash
set -euo pipefail

# Allocates a pseudo terminal pair for development when no hardware UART is connected.
python3 - <<'PY'
import os
import pty
import sys

def fd_name(fd):
    try:
        return os.ttyname(fd)
    except OSError:
        candidates = [
            f"/proc/self/fd/{fd}",
            f"/proc/{os.getpid()}/fd/{fd}",
            f"/dev/fd/{fd}",
        ]
        for candidate in candidates:
            if os.path.exists(candidate):
                try:
                    return os.path.realpath(candidate)
                except OSError:
                    continue
        raise

master, slave = pty.openpty()
try:
    master_name = fd_name(master)
    slave_name = fd_name(slave)
except OSError as exc:
    print(f"Failed to resolve PTY path: {exc}", file=sys.stderr)
    sys.exit(1)

print(f"MASTER={master_name}")
print(f"SLAVE={slave_name}")
PY
