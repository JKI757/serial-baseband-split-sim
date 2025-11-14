package main

import (
	"context"
	"encoding/base64"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"os/signal"
	"strings"
	"sync"
	"syscall"
	"time"

	"go_gateway_sim/internal/serial"
	"go_gateway_sim/internal/wire"
)

type logDest int

const (
	destStdout logDest = iota
	destStderr
	destRaw
)

type logger struct {
	stdout io.Writer
	stderr io.Writer
	raw    io.Writer
	mu     sync.Mutex
}

func newLogger(raw io.Writer) *logger {
	return &logger{
		stdout: os.Stdout,
		stderr: os.Stderr,
		raw:    raw,
	}
}

func (l *logger) printf(dest logDest, format string, args ...interface{}) {
	l.mu.Lock()
	defer l.mu.Unlock()
	l.printfLocked(dest, format, args...)
}

func (l *logger) printfLocked(dest logDest, format string, args ...interface{}) {
	var w io.Writer
	switch dest {
	case destStdout:
		w = l.stdout
	case destRaw:
		w = l.raw
	default:
		w = l.stderr
	}
	if w == nil {
		return
	}
	fmt.Fprintf(w, format, args...)
	if !strings.HasSuffix(format, "\n") {
		fmt.Fprint(w, "\n")
	}
}

func (l *logger) rawDump(direction byte, data []byte) {
	if l == nil || l.raw == nil || len(data) == 0 {
		return
	}
	encoded := base64.StdEncoding.EncodeToString(data)
	l.printf(destRaw, "%c %s", direction, encoded)
}

func (l *logger) hexDump(direction byte, offset *int, data []byte) {
	if l == nil || offset == nil || len(data) == 0 {
		return
	}
	l.mu.Lock()
	defer l.mu.Unlock()
	for i := 0; i < len(data); i += 16 {
		end := i + 16
		if end > len(data) {
			end = len(data)
		}
		hexPart, asciiPart := formatChunk(data[i:end])
		l.printfLocked(destStdout, "[GW][%c] %08X  %s  %s", direction, *offset+i, hexPart, asciiPart)
	}
	*offset += len(data)
}
type gateway struct {
	port          *serial.Port
	txSeq         byte
	commandPeriod time.Duration
	lastCmd       byte
	logger        *logger
	rxOffset      int
	txOffset      int
}

func main() {
	var serialPath string
	var baud int
	var period time.Duration
	var rawLog string
	envPath := os.Getenv("SIM_UART_GATEWAY_DEV")
	flag.StringVar(&serialPath, "serial", envPath, "path to serial UART device")
	flag.IntVar(&baud, "baud", 115200, "baud rate")
	flag.DurationVar(&period, "command-period", 500*time.Millisecond, "command send interval")
	flag.StringVar(&rawLog, "raw-log", "", "append raw UART samples (with direction byte) to file")
	flag.Parse()

	if serialPath == "" {
		fmt.Fprintln(os.Stderr, "serial device required via -serial or SIM_UART_GATEWAY_DEV")
		os.Exit(1)
	}

	port, err := serial.Open(serialPath, baud)
	if err != nil {
		fmt.Fprintf(os.Stderr, "failed to open %s: %v\n", serialPath, err)
		os.Exit(1)
	}
	defer port.Close()

	ctx, cancel := signal.NotifyContext(context.Background(), syscall.SIGINT, syscall.SIGTERM)
	defer cancel()

	var rawFile *os.File
	if rawLog != "" {
		f, err := os.OpenFile(rawLog, os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0o644)
		if err != nil {
			fmt.Fprintf(os.Stderr, "failed to open raw log: %v\n", err)
			os.Exit(1)
		}
		rawFile = f
		defer rawFile.Close()
	}

	logSink := newLogger(rawFile)
	logSink.printf(destStderr, "[GW] UART %s @ %d opened", serialPath, baud)

	gw := &gateway{port: port, commandPeriod: period, logger: logSink}
	if err := gw.run(ctx); err != nil && !errors.Is(err, context.Canceled) {
		fmt.Fprintf(os.Stderr, "gateway error: %v\n", err)
		os.Exit(1)
	}
}

func (g *gateway) run(ctx context.Context) error {
	frames := make(chan []byte, 16)
	errs := make(chan error, 1)
	go g.readLoop(ctx, frames, errs)

	ticker := time.NewTicker(g.commandPeriod)
	defer ticker.Stop()

	for {
		select {
		case <-ctx.Done():
			return ctx.Err()
		case frame := <-frames:
			g.handleFrame(frame)
		case <-ticker.C:
			if err := g.sendCommand(); err != nil {
				return err
			}
		case err := <-errs:
			return err
		}
	}
}

func (g *gateway) readLoop(ctx context.Context, frames chan<- []byte, errs chan<- error) {
	buffer := make([]byte, 256)
	frame := make([]byte, 0, 2048)

	for {
		select {
		case <-ctx.Done():
			return
		default:
		}
		n, err := g.port.Read(buffer)
		if err != nil {
			if errors.Is(err, os.ErrClosed) || errors.Is(err, syscall.EBADF) {
				return
			}
			errs <- fmt.Errorf("serial read: %w", err)
			return
		}
		if n > 0 {
			g.dump('R', buffer[:n])
			g.rawDump('R', buffer[:n])
		}

		for i := 0; i < n; i++ {
			b := buffer[i]
			if b == 0x00 {
				if len(frame) > 0 {
					payload := make([]byte, len(frame))
					copy(payload, frame)
					select {
					case frames <- payload:
					case <-ctx.Done():
						return
					}
					frame = frame[:0]
				}
				continue
			}
			if len(frame) >= 2048 {
				frame = frame[:0]
				continue
			}
			frame = append(frame, b)
		}
	}
}

func (g *gateway) handleFrame(frame []byte) {
	decoded, err := wire.DecodeCOBS(frame)
	if err != nil {
		g.logInfo("Decode error: %v", err)
		return
	}
	pkt, err := wire.ParsePacket(decoded)
	if err != nil {
		g.logInfo("Packet error: %v", err)
		return
	}
	for _, tlv := range pkt.TLVs {
		switch tlv.Tag {
		case wire.TLVBaseband:
			g.logBaseband(pkt, tlv)
		case wire.TLVResponse:
			g.logResponse(pkt, tlv)
		case wire.TLVDebug:
			g.logDebug(pkt, tlv)
		case wire.TLVCommand:
			g.logCommand(pkt, tlv)
		default:
			g.logInfo("RX TLV tag=0x%02X len=%d seq=%d data_b64=%s", tlv.Tag, len(tlv.Value), pkt.Seq, base64.StdEncoding.EncodeToString(tlv.Value))
		}
	}
}

func (g *gateway) logBaseband(pkt *wire.Packet, tlv wire.TLV) {
	if len(tlv.Value) < 4 {
		g.logInfo("RX Baseband TLV malformed seq=%d", pkt.Seq)
		return
	}
	stream := tlv.Value[0]
	format := tlv.Value[1]
	duration := uint16(tlv.Value[2]) | uint16(tlv.Value[3])<<8
	sampleBytes := len(tlv.Value) - 4
	g.logInfo("RX Baseband TLV %d bytes seq=%d stream=%d format=%d dur=%dms", sampleBytes, pkt.Seq, stream, format, duration)
}

func (g *gateway) logResponse(pkt *wire.Packet, tlv wire.TLV) {
	if len(tlv.Value) < 2 {
		g.logInfo("RX RESPONSE malformed seq=%d", pkt.Seq)
		return
	}
	cmd := tlv.Value[0]
	status := tlv.Value[1]
	payload := ""
	if len(tlv.Value) > 2 {
		payload = base64.StdEncoding.EncodeToString(tlv.Value[2:])
	}
	g.logInfo("RX RESPONSE %s status=%d seq=%d data_b64=%s", commandName(cmd), status, pkt.Seq, payload)
}

func (g *gateway) logDebug(pkt *wire.Packet, tlv wire.TLV) {
	if len(tlv.Value) < 4 {
		g.logInfo("RX DEBUG len=%d seq=%d", len(tlv.Value), pkt.Seq)
		return
	}
	debugID := tlv.Value[0]
	flags := tlv.Value[1]
	value := tlv.Value[2:]
	g.logInfo("RX DEBUG id=%d flags=0x%02X len=%d seq=%d data=%X", debugID, flags, len(value), pkt.Seq, value)
}

func (g *gateway) sendCommand() error {
	cmd := byte(0x01)
	payload := []byte{cmd, 0x00, 0x00}
	pkt := wire.Packet{
		Flags: 0,
		Seq:   g.nextSeq(),
		Type:  wire.TypeControl,
		TLVs: []wire.TLV{
			{Tag: wire.TLVCommand, Value: payload},
		},
	}
	raw, err := pkt.MarshalBinary()
	if err != nil {
		return err
	}
	frame := append(wire.EncodeCOBS(raw), 0x00)
	if _, err := g.port.Write(frame); err != nil {
		return fmt.Errorf("serial write: %w", err)
	}
	g.dump('T', frame)
	g.rawDump('T', frame)
	g.logInfo("Sent CMD %s seq=%d", commandName(cmd), pkt.Seq)
	g.lastCmd = cmd
	return nil
}

func (g *gateway) logCommand(pkt *wire.Packet, tlv wire.TLV) {
	g.logInfo("RX COMMAND TLV len=%d seq=%d data_b64=%s", len(tlv.Value), pkt.Seq, base64.StdEncoding.EncodeToString(tlv.Value))
}

func (g *gateway) nextSeq() byte {
	seq := g.txSeq
	g.txSeq++
	return seq
}

func commandName(cmd byte) string {
	switch cmd {
	case 0x01:
		return "Ping"
	case 0x02:
		return "SetRate"
	default:
		return fmt.Sprintf("0x%02X", cmd)
	}
}

func (g *gateway) dump(direction byte, data []byte) {
	if g == nil || g.logger == nil || len(data) == 0 {
		return
	}
	offset := &g.rxOffset
	if direction == 'T' {
		offset = &g.txOffset
	}
	g.logger.hexDump(direction, offset, data)
}

func (g *gateway) rawDump(direction byte, data []byte) {
	if g == nil || g.logger == nil || len(data) == 0 {
		return
	}
	g.logger.rawDump(direction, data)
}

func (g *gateway) logInfo(format string, args ...interface{}) {
	if g != nil && g.logger != nil {
		g.logger.printf(destStderr, "[GW] "+format, args...)
		return
	}
	fmt.Fprintf(os.Stderr, "[GW] "+format+"\n", args...)
}

func formatChunk(chunk []byte) (string, string) {
	hexParts := make([]string, 0, 16)
	var asciiBuilder strings.Builder
	for _, b := range chunk {
		hexParts = append(hexParts, fmt.Sprintf("%02X", b))
		if b >= 32 && b < 127 {
			asciiBuilder.WriteByte(b)
		} else {
			asciiBuilder.WriteByte('.')
		}
	}
	for i := len(chunk); i < 16; i++ {
		hexParts = append(hexParts, "  ")
	}
	return strings.Join(hexParts, " "), asciiBuilder.String()
}
