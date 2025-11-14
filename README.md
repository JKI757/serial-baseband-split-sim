# UART Communications Simulator

This repository contains a UART-based development environment for validating the binary framing shared between the Raspberry Pi gateway and the STM32F411 firmware. Both simulators talk to a real serial device (any `/dev/tty*` exposed by USB-UART adapters) so you can keep the host behaviour identical to the field deployment. A helper script is provided to generate a pseudo-terminal pair when hardware is unavailable, but the simulators themselves only speak UART.

## Layout

```
prd/uart_sim_prd.md        – reference requirements
c_firmware_sim/            – STM32 firmware simulator (C11, POSIX UART)
  src/{cobs,wire,main}.c
  bin/fw_sim               – compiled binary
go_gateway_sim/            – Go gateway simulator + framing libs
  cmd/gateway_sim/main.go
  internal/{serial,wire}
  bin/gateway_sim          – compiled binary
scripts/
  build.sh                 – builds both binaries
  run_sim.sh               – tmux orchestrator
  create_pty_pair.sh       – helper PTYs for laptop-only demos
  pty_bridge.py            – persistent PTY bridge used by `--use-pty`
  base64_pretty.py         – pretty-printer for direction-prefixed base64 logs
  pretty_bytes.py          – hexdump-style printer for PTY stdout (hex + ASCII)
.logs/uart_raw.log         – live UART capture (direction-prefixed)
```

## Building

```bash
scripts/build.sh
```

This compiles the firmware simulator (`cc -std=c11`) and the Go gateway (`go build ./cmd/gateway_sim`). The resulting binaries live under `c_firmware_sim/bin` and `go_gateway_sim/bin`.

## Running with Real UARTs

Grab two USB-UART adapters (or any pair of cross-connected serial devices), tie the TX/RX pins together, and note the device paths. Then run:

```bash
scripts/run_sim.sh \
  --gateway-dev /dev/ttyUSB0 \
  --firmware-dev /dev/ttyUSB1 \
  --baud 115200
```

The script launches a `tmux` session named `m17sim` with three vertically stacked panes:

1. Go gateway simulator prints `[GW][T]` / `[GW][R]` hex+ASCII dumps directly (no tmux filters), interleaved with its structured logs.
2. C firmware simulator’s stdout is piped through `scripts/pretty_bytes.py`, giving you the same readable hex+ASCII stream alongside its stderr logs.
3. Live tail of `.logs/uart_raw.log` piped through `scripts/base64_pretty.py`, so gateway RX/TX bursts show up as a running hexdump even though the underlying file stores direction-prefixed base64.

Because hardware UARTs cannot be passively tapped in software, this log-based tap replaces the PTY sniffer described in the PRD. When you do want the original PTY workflow (for example on a laptop with no adapters), add `--use-pty` and the helper (backed by `scripts/pty_bridge.py`) will allocate and bridge a pseudo-terminal pair automatically.

Attach to the tmux session via `tmux attach -t m17sim` and press `Ctrl+C` inside the panes to stop individual simulators. Killing any pane tears down the session cleanly.

### Environment Variables

Instead of CLI flags you can set:

- `SIM_UART_GATEWAY_DEV` – default for `--gateway-dev`
- `SIM_UART_FIRMWARE_DEV` – default for `--firmware-dev`

The firmware simulator also understands `SIM_UART_FIRMWARE_DEV` directly so you can run it standalone:

```bash
c_firmware_sim/bin/fw_sim -d /dev/tty.usbserial-1430 -b 230400
```

Likewise the Go gateway can run outside tmux:

```bash
go_gateway_sim/bin/gateway_sim \
  -serial /dev/tty.usbserial-1430 \
  -baud 230400 \
  -command-period 500ms \
  -raw-log /tmp/uart_raw.bin
```

## Notes

- Both simulators speak the shared COBS + TLV framing (STX header, TLVs with little-endian lengths).
- The firmware emits baseband TLVs every 20–40 ms, periodic debug TLVs, and immediate responses to commands.
- The gateway sends a ping command every 500 ms, parses baseband/control/debug TLVs, and keeps a raw UART capture for hexdump purposes.
- When using real hardware you may still want electrical isolation (null modem adapter) to keep RX/TX straight; the firmware sim expects CTS/RTS to be ignored and configures the line for 8N1.
- The hexdump pane consumes the raw log file, so if you truncate it mid-run the view will momentarily pause until new bytes arrive.

Refer to `prd/uart_sim_prd.md` for the detailed framing specification and future extension ideas.
