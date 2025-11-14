package wire

import "fmt"

// EncodeCOBS performs COBS encoding on the provided payload.
func EncodeCOBS(in []byte) []byte {
	if len(in) == 0 {
		return []byte{0x01}
	}
	out := make([]byte, len(in)+len(in)/254+2)
	readIndex := 0
	writeIndex := 1
	codeIndex := 0
	code := byte(1)

	for readIndex < len(in) {
		if in[readIndex] == 0 {
			out[codeIndex] = code
			codeIndex = writeIndex
			writeIndex++
			code = 1
			readIndex++
			continue
		}
		out[writeIndex] = in[readIndex]
		writeIndex++
		readIndex++
		code++
		if code == 0xFF {
			out[codeIndex] = code
			codeIndex = writeIndex
			writeIndex++
			code = 1
		}
	}
	out[codeIndex] = code
	return out[:writeIndex]
}

// DecodeCOBS reverses COBS encoding.
func DecodeCOBS(in []byte) ([]byte, error) {
	out := make([]byte, len(in))
	readIndex := 0
	writeIndex := 0

	for readIndex < len(in) {
		code := in[readIndex]
		if code == 0 {
			return nil, fmt.Errorf("zero code encountered")
		}
		readIndex++
		for i := byte(1); i < code; i++ {
			if readIndex >= len(in) {
				return nil, fmt.Errorf("decode overflow")
			}
			out[writeIndex] = in[readIndex]
			writeIndex++
			readIndex++
		}
		if code < 0xFF && readIndex < len(in) {
			out[writeIndex] = 0
			writeIndex++
		}
	}
	return out[:writeIndex], nil
}
