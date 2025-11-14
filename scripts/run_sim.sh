#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SESSION="m17sim"
BAUD=115200
USE_PTY=false
SKIP_BUILD=false
COMMAND_PERIOD="500ms"
GATEWAY_DEV="${SIM_UART_GATEWAY_DEV:-}"
FIRMWARE_DEV="${SIM_UART_FIRMWARE_DEV:-}"
RAW_LOG=""
BRIDGE_INFO=""
BRIDGE_PID=""

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]
  --gateway-dev <path>   Serial device for Go gateway (default \$SIM_UART_GATEWAY_DEV)
  --firmware-dev <path>  Serial device for firmware sim (default \$SIM_UART_FIRMWARE_DEV)
  --baud <rate>          Baud rate (default $BAUD)
  --command-period <d>   Command interval passed to gateway (default $COMMAND_PERIOD)
  --session <name>       tmux session name (default $SESSION)
  --use-pty              Allocate a development PTY pair automatically
  --raw-log <path>       File for raw UART capture (default .logs/uart_raw.bin)
  --no-build             Skip rebuilding binaries
  -h, --help             Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --gateway-dev)
            GATEWAY_DEV="$2"
            shift 2
            ;;
        --firmware-dev)
            FIRMWARE_DEV="$2"
            shift 2
            ;;
        --baud)
            BAUD="$2"
            shift 2
            ;;
        --command-period)
            COMMAND_PERIOD="$2"
            shift 2
            ;;
        --session)
            SESSION="$2"
            shift 2
            ;;
        --use-pty)
            USE_PTY=true
            shift
            ;;
        --raw-log)
            RAW_LOG="$2"
            shift 2
            ;;
        --no-build)
            SKIP_BUILD=true
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option $1" >&2
            usage
            exit 1
            ;;
    esac
done

resolve_fd_path() {
    local path="$1"
    if [[ "$path" != /dev/fd/* ]]; then
        printf '%s' "$path"
        return
    fi

    local resolved
    resolved="$(
        FD_NUM="${path#/dev/fd/}" python3 - <<'PY' 2>/dev/null || true
import os
fd = os.environ.get("FD_NUM")
try:
    fd_num = int(fd)
except (TypeError, ValueError):
    raise SystemExit
try:
    print(os.ttyname(fd_num))
except OSError:
    target = os.path.realpath(f"/dev/fd/{fd_num}")
    print(target)
PY
    )"

    if [[ -n "$resolved" ]]; then
        printf '%s' "$resolved"
    else
        printf '%s' "$path"
    fi
}

if $USE_PTY; then
    BRIDGE_INFO="$(mktemp)"
    "$ROOT_DIR/scripts/pty_bridge.py" --announce-file "$BRIDGE_INFO" &
    BRIDGE_PID=$!
    for _ in {1..50}; do
        if [[ -s "$BRIDGE_INFO" ]]; then
            # shellcheck disable=SC1090
            source "$BRIDGE_INFO"
            break
        fi
        sleep 0.1
    done
    if [[ -z "${GATEWAY_DEV:-}" || -z "${FIRMWARE_DEV:-}" ]]; then
        echo "PTY bridge did not provide device paths" >&2
        kill "$BRIDGE_PID" 2>/dev/null || true
        exit 1
    fi
    if ! kill -0 "$BRIDGE_PID" 2>/dev/null; then
        echo "PTY bridge exited unexpectedly" >&2
        exit 1
    fi
fi

# Resolve /dev/fd/* symlinks so wrapper scripts can reopen the actual PTY.
if [[ -n "$GATEWAY_DEV" ]]; then
    GATEWAY_DEV="$(resolve_fd_path "$GATEWAY_DEV")"
fi
if [[ -n "$FIRMWARE_DEV" ]]; then
    FIRMWARE_DEV="$(resolve_fd_path "$FIRMWARE_DEV")"
fi

if [[ -z "$GATEWAY_DEV" || -z "$FIRMWARE_DEV" ]]; then
    echo "Both --gateway-dev and --firmware-dev must be provided (or set via SIM_UART_* env)." >&2
    exit 1
fi

if ! $SKIP_BUILD; then
    "$ROOT_DIR/scripts/build.sh"
fi

if tmux has-session -t "$SESSION" 2>/dev/null; then
    echo "tmux session $SESSION already exists. Attach with: tmux attach -t $SESSION" >&2
    exit 1
fi

LOG_DIR="$ROOT_DIR/.logs"
mkdir -p "$LOG_DIR"
if [[ -z "$RAW_LOG" ]]; then
    RAW_LOG="$LOG_DIR/uart_raw.log"
fi
: >"$RAW_LOG"

GW_BIN="$ROOT_DIR/go_gateway_sim/bin/gateway_sim"
FW_BIN="$ROOT_DIR/c_firmware_sim/bin/fw_sim"

if [[ ! -x "$GW_BIN" || ! -x "$FW_BIN" ]]; then
    echo "Binaries missing. Run scripts/build.sh first." >&2
    exit 1
fi

printf -v GO_CMD "cd %q && SIM_UART_GATEWAY_DEV=%q %q -serial %q -baud %q -command-period %q -raw-log %q" \
    "$ROOT_DIR" "$GATEWAY_DEV" "$GW_BIN" "$GATEWAY_DEV" "$BAUD" "$COMMAND_PERIOD" "$RAW_LOG"
printf -v FW_CMD "cd %q && SIM_UART_FIRMWARE_DEV=%q %q -d %q -b %q | %q" \
    "$ROOT_DIR" "$FIRMWARE_DEV" "$FW_BIN" "$FIRMWARE_DEV" "$BAUD" "$ROOT_DIR/scripts/pretty_bytes.py"
printf -v RAW_CMD "cd %q && tail -F %q | %q" \
    "$ROOT_DIR" "$RAW_LOG" "$ROOT_DIR/scripts/base64_pretty.py"

tmux new-session -d -s "$SESSION" -n sim
tmux send-keys -t "$SESSION":0.0 "$GO_CMD" C-m
tmux split-window -v -t "$SESSION":0.0
tmux send-keys -t "$SESSION":0.1 "$FW_CMD" C-m
tmux split-window -v -t "$SESSION":0.1
tmux send-keys -t "$SESSION":0.2 "$RAW_CMD" C-m
tmux select-pane -t "$SESSION":0.0

cleanup() {
    tmux kill-session -t "$SESSION" 2>/dev/null || true
    if [[ -n "$BRIDGE_PID" ]]; then
        kill "$BRIDGE_PID" 2>/dev/null || true
    fi
    if [[ -n "$BRIDGE_INFO" && -f "$BRIDGE_INFO" ]]; then
        rm -f "$BRIDGE_INFO"
    fi
}

trap cleanup EXIT

tmux attach -t "$SESSION"
