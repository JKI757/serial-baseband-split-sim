package serial

import (
	"fmt"
	"os"
	"syscall"
)

// Port is a thin wrapper around a POSIX serial file descriptor.
type Port struct {
	file *os.File
	path string
	baud int
}

// Open initialises and returns a new Port.
func Open(path string, baud int) (*Port, error) {
	fd, err := syscall.Open(path, syscall.O_RDWR|syscall.O_NOCTTY|syscall.O_NONBLOCK, 0)
	if err != nil {
		return nil, fmt.Errorf("open %s: %w", path, err)
	}
	if err := configurePlatform(fd, baud); err != nil {
		syscall.Close(fd)
		return nil, err
	}
	if err := syscall.SetNonblock(fd, false); err != nil {
		syscall.Close(fd)
		return nil, fmt.Errorf("setnonblock: %w", err)
	}
	file := os.NewFile(uintptr(fd), path)
	return &Port{file: file, path: path, baud: baud}, nil
}

// Read reads from the serial port.
func (p *Port) Read(buf []byte) (int, error) {
	return p.file.Read(buf)
}

// Write writes data to the serial port.
func (p *Port) Write(buf []byte) (int, error) {
	return p.file.Write(buf)
}

// Close closes the port.
func (p *Port) Close() error {
	return p.file.Close()
}

// Name returns the device path.
func (p *Port) Name() string {
	return p.path
}

// Baud returns the configured baud rate.
func (p *Port) Baud() int {
	return p.baud
}
