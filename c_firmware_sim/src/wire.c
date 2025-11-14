#include "wire.h"

#include <string.h>

static size_t write_tlv(uint8_t *dst, size_t offset, const struct wire_tlv *tlv, size_t capacity) {
    if (offset + 3 + tlv->length > capacity) {
        return 0;
    }
    dst[offset++] = tlv->tag;
    dst[offset++] = (uint8_t)(tlv->length & 0xFF);
    dst[offset++] = (uint8_t)((tlv->length >> 8) & 0xFF);
    if (tlv->length && tlv->value) {
        memcpy(&dst[offset], tlv->value, tlv->length);
    }
    return offset + tlv->length;
}

size_t wire_pack(const struct wire_packet *pkt, uint8_t *out, size_t out_capacity) {
    if (!pkt || pkt->count > WIRE_MAX_TLVS || out_capacity < 5) {
        return 0;
    }

    size_t offset = 0;
    out[offset++] = WIRE_STX;
    out[offset++] = pkt->flags;
    out[offset++] = pkt->seq;
    out[offset++] = pkt->type;
    out[offset++] = pkt->count;

    for (uint8_t i = 0; i < pkt->count; ++i) {
        size_t next = write_tlv(out, offset, &pkt->tlvs[i], out_capacity);
        if (!next) {
            return 0;
        }
        offset = next;
    }

    return offset;
}

static int parse_tlv(const uint8_t *buf, size_t len, size_t *offset, struct wire_tlv *tlv) {
    if (*offset + 3 > len) {
        return -1;
    }
    tlv->tag = buf[(*offset)++];
    uint16_t lo = buf[(*offset)++];
    uint16_t hi = buf[(*offset)++];
    tlv->length = (uint16_t)(lo | (hi << 8));
    if (*offset + tlv->length > len) {
        return -1;
    }
    tlv->value = &buf[*offset];
    *offset += tlv->length;
    return 0;
}

int wire_unpack(const uint8_t *buf, size_t len, struct wire_packet *pkt) {
    if (!buf || !pkt || len < 5 || buf[0] != WIRE_STX) {
        return -1;
    }

    pkt->flags = buf[1];
    pkt->seq = buf[2];
    pkt->type = buf[3];
    pkt->count = buf[4];
    if (pkt->count > WIRE_MAX_TLVS) {
        return -1;
    }

    size_t offset = 5;
    for (uint8_t i = 0; i < pkt->count; ++i) {
        if (parse_tlv(buf, len, &offset, &pkt->tlvs[i]) != 0) {
            return -1;
        }
    }

    return 0;
}
