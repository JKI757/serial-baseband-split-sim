//go:build darwin

package serial

import (
	"fmt"
	"syscall"
	"unsafe"
)

func baudFlag(baud int) (uint64, error) {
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
	if _, _, errno := syscall.Syscall6(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TIOCGETA), uintptr(unsafe.Pointer(&term)), 0, 0, 0); errno != 0 {
		return fmt.Errorf("tcgeta: %w", errno)
	}

	term.Iflag = syscall.IGNPAR
	term.Oflag = 0
	term.Lflag = 0
	term.Cflag &^= syscall.CSIZE | syscall.PARENB | syscall.PARODD | syscall.CSTOPB
	term.Cflag |= syscall.CS8 | syscall.CLOCAL | syscall.CREAD
	term.Cc[syscall.VMIN] = 1
	term.Cc[syscall.VTIME] = 0
	term.Ispeed = flag
	term.Ospeed = flag

	if _, _, errno := syscall.Syscall6(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TIOCSETA), uintptr(unsafe.Pointer(&term)), 0, 0, 0); errno != 0 {
		return fmt.Errorf("tcseta: %w", errno)
	}
	return nil
}
