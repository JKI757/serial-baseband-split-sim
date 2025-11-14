package wire

import "fmt"

const (
	StxMarker = 0xA5

	TypeBaseband = 0x01
	TypeControl  = 0x02
	TypeDebug    = 0x03
	TypeMixed    = 0x04
)

const (
	TLVBaseband = 0x01
	TLVCommand  = 0x02
	TLVResponse = 0x03
	TLVDebug    = 0x04
)

// Packet represents a full decoded packet.
type Packet struct {
	Flags byte
	Seq   byte
	Type  byte
	TLVs  []TLV
}

// MarshalBinary serializes the packet without COBS framing.
func (p Packet) MarshalBinary() ([]byte, error) {
	if len(p.TLVs) > 0xFF {
		return nil, fmt.Errorf("too many TLVs")
	}
	payload, err := EncodeTLVs(p.TLVs)
	if err != nil {
		return nil, err
	}
	buf := make([]byte, 5+len(payload))
	buf[0] = StxMarker
	buf[1] = p.Flags
	buf[2] = p.Seq
	buf[3] = p.Type
	buf[4] = byte(len(p.TLVs))
	copy(buf[5:], payload)
	return buf, nil
}

// ParsePacket decodes the packet from a wire buffer.
func ParsePacket(buf []byte) (*Packet, error) {
	if len(buf) < 5 {
		return nil, fmt.Errorf("buffer too short")
	}
	if buf[0] != StxMarker {
		return nil, fmt.Errorf("bad stx 0x%02X", buf[0])
	}
	count := int(buf[4])
	tlvs, err := ParseTLVs(buf[5:], count)
	if err != nil {
		return nil, err
	}
	return &Packet{
		Flags: buf[1],
		Seq:   buf[2],
		Type:  buf[3],
		TLVs:  tlvs,
	}, nil
}
