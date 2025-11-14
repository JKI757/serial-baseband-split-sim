#!/usr/bin/env python3
import argparse
import errno
import os
import signal
import sys
import time
from select import select
from pathlib import Path


def write_announcement(path: Path, master: str, slave: str):
    lines = [
        f"GATEWAY_DEV={master}\n",
        f"FIRMWARE_DEV={slave}\n",
    ]
    path.write_text("".join(lines))


def bridge(master_a, master_b):
    running = True

    def shutdown(signum, frame):
        nonlocal running
        running = False

    signal.signal(signal.SIGINT, shutdown)
    signal.signal(signal.SIGTERM, shutdown)

    while running:
        try:
            readable, _, _ = select([master_a, master_b], [], [], 0.5)
        except OSError as exc:
            if exc.errno == errno.EINTR:
                continue
            break
        if not readable:
            continue
        for fd in readable:
            try:
                data = os.read(fd, 1024)
            except OSError as exc:
                if exc.errno in (errno.EIO, errno.EBADF):
                    time.sleep(0.05)
                    continue
                running = False
                break
            if not data:
                time.sleep(0.05)
                continue
            target = master_b if fd == master_a else master_a
            try:
                os.write(target, data)
            except OSError as exc:
                if exc.errno in (errno.EIO, errno.EBADF):
                    time.sleep(0.05)
                    continue
                running = False
                break


def main():
    parser = argparse.ArgumentParser(description="Persistent PTY bridge for --use-pty")
    parser.add_argument("--announce-file", type=Path, required=True, help="File to write PTY paths into")
    args = parser.parse_args()

    try:
        master_a, slave_a = os.openpty()
        master_b, slave_b = os.openpty()
    except OSError as exc:
        print(f"Failed to allocate PTY pair: {exc}", file=sys.stderr)
        return 1

    try:
        dev_a = os.ttyname(slave_a)
        dev_b = os.ttyname(slave_b)
    except OSError as exc:
        print(f"Failed to resolve PTY names: {exc}", file=sys.stderr)
        os.close(master_a)
        os.close(master_b)
        os.close(slave_a)
        os.close(slave_b)
        return 1

    write_announcement(args.announce_file, dev_a, dev_b)

    os.close(slave_a)
    os.close(slave_b)

    try:
        bridge(master_a, master_b)
    finally:
        os.close(master_a)
        os.close(master_b)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
