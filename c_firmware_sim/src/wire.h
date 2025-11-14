#ifndef WIRE_H
#define WIRE_H

#include <stddef.h>
#include <stdint.h>

#define WIRE_STX 0xA5
#define WIRE_MAX_TLVS 4
#define WIRE_MAX_PACKET_SIZE 2048
#define WIRE_MAX_FRAME_SIZE 2304

enum wire_packet_type {
    WIRE_PACKET_BASEBAND = 0x01,
    WIRE_PACKET_CONTROL = 0x02,
    WIRE_PACKET_DEBUG = 0x03,
    WIRE_PACKET_MIXED = 0x04
};

enum wire_tlv_type {
    WIRE_TLV_BASEBAND = 0x01,
    WIRE_TLV_COMMAND = 0x02,
    WIRE_TLV_RESPONSE = 0x03,
    WIRE_TLV_DEBUG = 0x04
};

struct wire_tlv {
    uint8_t tag;
    uint16_t length;
    const uint8_t *value;
};

struct wire_packet {
    uint8_t flags;
    uint8_t seq;
    uint8_t type;
    uint8_t count;
    struct wire_tlv tlvs[WIRE_MAX_TLVS];
};

size_t wire_pack(const struct wire_packet *pkt, uint8_t *out, size_t out_capacity);
int wire_unpack(const uint8_t *buf, size_t len, struct wire_packet *pkt);

#endif /* WIRE_H */
