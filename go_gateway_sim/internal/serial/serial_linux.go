//go:build linux

package serial

import (
	"fmt"
	"syscall"
	"unsafe"
)

func baudFlag(baud int) (uint32, error) {
	switch baud {
	case 9600:
		return syscall.B9600, nil
	case 19200:
		return syscall.B19200, nil
	case 38400:
		return syscall.B38400, nil
	case 57600:
		return syscall.B57600, nil
	case 115200:
		return syscall.B115200, nil
	case 230400:
		return syscall.B230400, nil
	case 460800:
		return syscall.B460800, nil
	case 921600:
		return syscall.B921600, nil
	default:
		return 0, fmt.Errorf("unsupported baud %d", baud)
	}
}

func configurePlatform(fd int, baud int) error {
	flag, err := baudFlag(baud)
	if err != nil {
		return err
	}

	var term syscall.Termios
	if _, _, errno := syscall.Syscall6(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TCGETS), uintptr(unsafe.Pointer(&term)), 0, 0, 0); errno != 0 {
		return fmt.Errorf("tcgets: %w", errno)
	}

	term.Iflag = syscall.IGNPAR
	term.Oflag = 0
	term.Lflag = 0
	term.Cflag &^= syscall.CSIZE | syscall.PARENB | syscall.PARODD | syscall.CSTOPB | syscall.CRTSCTS
	term.Cflag |= syscall.CS8 | syscall.CLOCAL | syscall.CREAD | flag
	term.Cc[syscall.VMIN] = 1
	term.Cc[syscall.VTIME] = 0
	term.Ispeed = flag
	term.Ospeed = flag

	if _, _, errno := syscall.Syscall6(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&term)), 0, 0, 0); errno != 0 {
		return fmt.Errorf("tcsets: %w", errno)
	}
	return nil
}
