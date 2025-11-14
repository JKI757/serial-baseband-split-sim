#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
C_SRC_DIR="$ROOT_DIR/c_firmware_sim/src"
C_BIN_DIR="$ROOT_DIR/c_firmware_sim/bin"
GO_DIR="$ROOT_DIR/go_gateway_sim"

mkdir -p "$C_BIN_DIR"
mkdir -p "$GO_DIR/bin"

echo "[build] Compiling firmware simulator..."
cc -std=c11 -Wall -Wextra -pedantic -O2 "$C_SRC_DIR"/*.c -o "$C_BIN_DIR/fw_sim"

echo "[build] Compiling Go gateway simulator..."
(cd "$GO_DIR" && go build -o bin/gateway_sim ./cmd/gateway_sim)

echo "[build] Done."
