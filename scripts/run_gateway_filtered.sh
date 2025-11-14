#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

if [[ $# -lt 5 ]]; then
    echo "Usage: $(basename "$0") <gateway_bin> <serial_dev> <baud> <command_period> <raw_log>" >&2
    exit 1
fi

GW_BIN="$1"
SERIAL_DEV="$2"
BAUD="$3"
PERIOD="$4"
RAW_LOG="$5"

export SIM_UART_GATEWAY_DEV="$SERIAL_DEV"

cd "$ROOT_DIR"
"$GW_BIN" \
    -serial "$SERIAL_DEV" \
    -baud "$BAUD" \
    -command-period "$PERIOD" \
    -raw-log "$RAW_LOG" \
    | "$SCRIPT_DIR/pretty_bytes.py"
