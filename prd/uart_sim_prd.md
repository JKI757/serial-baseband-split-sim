# UART Communications Simulator + Unified C/Go Framing Implementation  
## Product Requirements Document (PRD)

## 1. System Overview

This PRD defines a complete simulation and development environment for a Raspberry Pi HAT containing a CC1200 RF front end and an STM32F411 microcontroller. The goal is to harden and validate the UART communications path between the MCU and the gateway software running on the Pi using a realistic software-based simulation framework.

The system will implement a unified binary framing protocol (COBS + TLV) directly consumable by both the C firmware and the Go gateway.  
The simulator must run the C firmware simulator and Go gateway simulator side‑by‑side in a tmux layout for visual observation.

The environment consists of:

1. **Go-based Gateway Simulator**
2. **C-based Firmware Simulator**
3. **Shared Framing Protocol (COBS + TLV)**
4. **tmux orchestration script to run both simulators simultaneously**

---

## 2. Functional Requirements

### 2.1 Go Gateway Simulator

The Go simulator must:

- Simulate the real gateway without requiring hardware.
- Communicate using a pseudo-terminal (PTY) or in-memory UART abstraction.
- Implement:
  - COBS decoding/encoding
  - Packet parsing
  - TLV parsing
- Receive **baseband TLVs** from the firmware sim.
- Validate:
  - chunk size  
  - sequencing  
  - timing  
  - continuity
- Send **command TLVs** periodically (default 500 ms).
- Handle **response TLVs** from firmware.
- Handle **debug TLVs**.
- Provide structured logging with timestamps.

The Go simulator does *not* require M17 demodulation.

---

### 2.2 C Firmware Simulator

The C firmware simulator must:

- Behave like the real STM32F411 firmware, using stdin/stdout as the UART.
- Implement:
  - COBS encoder/decoder
  - Packet encoder/decoder
  - TLV encoder/decoder
- Emit **baseband TLVs** every 20–40 ms:
  - 480–960 samples per frame
  - 8‑bit or 16‑bit PCM supported
- Accept **command TLVs**:
  - Dispatch to internal command handlers
  - Generate **response TLVs**
- Emit **debug TLVs** periodically.
- Maintain sequence numbers and direction flags.
- Log clearly to stderr.

---

### 2.3 tmux Orchestration Script

A shell script (`run_sim.sh`) must:

- Launch a root tmux session with **three panes**:
  1. Go gateway simulator
  2. C firmware simulator
  3. Live hex dump of the PTY
- Allocate a PTY pair:
  - Gateway sim binds to master side
  - Firmware sim binds to slave side
- Label and format panes cleanly.
- Exit cleanly when any pane terminates or on Ctrl‑C.

---

## 3. Framing Protocol Specification

### 3.1 Physical Layer: COBS Framing

Each packet is wrapped in COBS and terminated with `0x00`:

```
[COBS(Packet)] 0x00 [COBS(Packet)] 0x00 ...
```

**Benefits:**
- No 0x00 bytes in payload
- Loss‑tolerant
- Fast resynchronization
- Easy in C and Go

---

### 3.2 Packet Structure

After COBS decoding:

```
+--------+--------+--------+--------+--------+-----+
|  STX   | Flags  |  Seq   |  Type  | Count  | TLVs...
+--------+--------+--------+--------+--------+-----+
  1 byte  1 byte   1 byte   1 byte   1 byte
```

Fields:

- **STX = 0xA5**
- **Flags:** bitmask (direction, errors)
- **Seq:** monotonically increasing per direction
- **Type:**
  - 0x01 Baseband
  - 0x02 Control
  - 0x03 Debug
  - 0x04 Mixed
- **Count:** how many TLVs follow

---

### 3.3 TLV Format (Tag–Length–Value)

Each TLV appears as:

```
+--------+--------+--------+--------+
| Tag    | LenLo  | LenHi  | Value...
+--------+--------+--------+--------+
```

---

### 3.4 TLV Types

#### **0x01 BASEBAND_CHUNK**

```
+--------+--------+--------+--------+--------+------+
| Stream | Format | MsLo   | MsHi   | Sample bytes...
+--------+--------+--------+--------+--------+------+
```

- Stream: logical ID (RX0, RX1, TX)
- Format: 0 = 8bit, 1 = 16bit LE
- Ms: duration or timestamp
- Sample bytes follow

#### **0x02 COMMAND**

```
+--------+--------+--------+------+
| CmdID  | Arg0   | Arg1   | ...
+--------+--------+--------+------+
```

#### **0x03 RESPONSE**

```
+--------+--------+--------+------+
| CmdID  | Status | Data...
+--------+--------+--------+------+
```

#### **0x04 DEBUG**

```
+--------+--------+--------+------+
| DebugID| Flags  | Data...
+--------+--------+--------+------+
```

---

## 4. Timing Requirements

### Baseband Emission

- Emit every **20 ms** (480 samples) or **40 ms** (960 samples)
- Allowed jitter: **≤ 3 ms**

### Command Timing

- Gateway sends COMMAND TLV every **500 ms**
- Firmware responds immediately using RESPONSE TLV

---

## 5. Logging Requirements

### Gateway Simulator Logging

```
[GW] RX Baseband TLV 480 bytes seq=12 stream=0
[GW] Sent CMD Ping seq=44
[GW] RX RESPONSE Ping OK seq=44
[GW] RX DEBUG irq=342 fifo=128
```

### Firmware Simulator Logging

```
[FW] Emit baseband: 480 bytes seq=87
[FW] Receive CMD Ping seq=44
[FW] Send RESPONSE Ping OK seq=44
[FW] Debug: fifo=128
```

---

## 6. Directory Layout

```
project/
  prd/uart_sim_prd.md
  c_firmware_sim/
    src/
      wire.h
      wire.c
      cobs.c
      cobs.h
      main.c
  go_gateway_sim/
    cmd/gateway_sim/main.go
    internal/wire/
      packet.go
      cobs.go
      tlv.go
  scripts/
    run_sim.sh
    create_pty_pair.sh
```

---

## 7. tmux Layout Specification

`run_sim.sh` must:

1. Launch a tmux session `m17sim`
2. Create panes:
   - Top-left: Go gateway simulator
   - Top-right: C firmware simulator
   - Bottom: hexdump of UART PTY
3. Synchronize window titles
4. Clean shutdown

---

## 8. Non‑Functional Requirements

- Endian-safe code
- Portable: Linux/macOS, cross-compilable to ARM Cortex‑M
- Stable for hours of continuous streaming
- Low CPU load

---

## 9. Deliverables

Codex must generate:

1. Go gateway simulator
2. C firmware simulator
3. COBS implementation (C + Go)
4. Packet/TLV implementation (C + Go)
5. tmux orchestration script
6. Build script
7. README.md explaining usage

---

## 10. Future Extensions

- Simulated UART noise (drops, corruption, jitter)
- Regression test mode
- Plug-in real M17 demod chain
- Visualization UI for packet inspection
