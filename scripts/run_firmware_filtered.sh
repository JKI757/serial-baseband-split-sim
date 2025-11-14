#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

if [[ $# -lt 3 ]]; then
    echo "Usage: $(basename "$0") <firmware_bin> <serial_dev> <baud>" >&2
    exit 1
fi

FW_BIN="$1"
SERIAL_DEV="$2"
BAUD="$3"

export SIM_UART_FIRMWARE_DEV="$SERIAL_DEV"

cd "$ROOT_DIR"
"$FW_BIN" -d "$SERIAL_DEV" -b "$BAUD" \
    | "$SCRIPT_DIR/pretty_bytes.py"
