#ifndef COBS_CRC16_H
#define COBS_CRC16_H

#include <stddef.h>
#include <stdint.h>

#define TLM_MAX_PAYLOAD 256U
#define TLM_HDR_SIZE    6U
#define TLM_CRC_SIZE    2U
#define TLM_MAX_RAW     (TLM_HDR_SIZE + TLM_MAX_PAYLOAD + TLM_CRC_SIZE)
/* Worst-case COBS overhead: 1 byte per 254 bytes + 1 overhead byte + 1 trailing 0x00. */
#define TLM_MAX_WIRE    (TLM_MAX_RAW + (TLM_MAX_RAW / 254U) + 2U)

#define TLM_TYPE_SENSOR_SAMPLE 0x01U
#define TLM_TYPE_CMD_PING      0x02U
#define TLM_TYPE_CMD_ACK       0x03U
#define TLM_TYPE_FAULT_REPORT  0x7FU

typedef struct {
    uint8_t  type;
    uint8_t  flags;
    uint16_t seq;
    uint16_t payload_len;
    uint8_t  payload[TLM_MAX_PAYLOAD];
} tlm_packet_t;

uint16_t crc16_ccitt(const uint8_t *data, size_t len);

/* Returns encoded byte count (without 0x00 delimiter), or 0 on error/overflow. */
size_t cobs_encode(const uint8_t *src, size_t len, uint8_t *dst, size_t dst_cap);

/* Returns decoded byte count, or 0 on malformed COBS input/overflow. */
size_t cobs_decode(const uint8_t *src, size_t len, uint8_t *dst, size_t dst_cap);

/*
 * Builds [type, flags, seq_be16, len_be16, payload, crc16_be16], COBS-encodes it,
 * and appends the 0x00 frame delimiter into wire_out. Returns total wire length.
 */
size_t tlm_packet_encode_wire(
    uint8_t        type,
    uint8_t        flags,
    uint16_t       seq,
    const uint8_t *payload,
    uint16_t       payload_len,
    uint8_t       *wire_out,
    size_t         wire_cap
);

/* Decodes a COBS frame (without trailing 0x00). Returns 0 on OK, -1 COBS err, -2 CRC/len err. */
int tlm_packet_decode_wire(const uint8_t *cobs_frame, size_t frame_len, tlm_packet_t *pkt_out);

#endif /* COBS_CRC16_H */
