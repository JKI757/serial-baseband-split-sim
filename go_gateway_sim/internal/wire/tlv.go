package wire

import (
	"encoding/binary"
	"fmt"
)

// TLV describes a single tag-length-value record.
type TLV struct {
	Tag   byte
	Value []byte
}

func (t TLV) encodedLength() (int, error) {
	if len(t.Value) > 0xFFFF {
		return 0, fmt.Errorf("value too large")
	}
	return 3 + len(t.Value), nil
}

// EncodeTLVs serializes TLVs into a contiguous buffer.
func EncodeTLVs(tlvs []TLV) ([]byte, error) {
	total := 0
	for _, tlv := range tlvs {
		n, err := tlv.encodedLength()
		if err != nil {
			return nil, err
		}
		total += n
	}
	buf := make([]byte, total)
	offset := 0
	for _, tlv := range tlvs {
		buf[offset] = tlv.Tag
		offset++
		binary.LittleEndian.PutUint16(buf[offset:], uint16(len(tlv.Value)))
		offset += 2
		copy(buf[offset:], tlv.Value)
		offset += len(tlv.Value)
	}
	return buf, nil
}

// ParseTLVs parses TLVs from a buffer.
func ParseTLVs(buf []byte, count int) ([]TLV, error) {
	var tlvs []TLV
	offset := 0
	for i := 0; i < count; i++ {
		if offset+3 > len(buf) {
			return nil, fmt.Errorf("truncated TLV")
		}
		tag := buf[offset]
		length := int(binary.LittleEndian.Uint16(buf[offset+1:]))
		offset += 3
		if offset+length > len(buf) {
			return nil, fmt.Errorf("invalid TLV length")
		}
		value := make([]byte, length)
		copy(value, buf[offset:offset+length])
		offset += length
		tlvs = append(tlvs, TLV{Tag: tag, Value: value})
	}
	if offset != len(buf) {
		return nil, fmt.Errorf("extra bytes after TLVs")
	}
	return tlvs, nil
}
