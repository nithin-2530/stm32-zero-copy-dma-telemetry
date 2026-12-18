#include "cobs_crc16.h"

#include <string.h>

uint16_t crc16_ccitt(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            if (crc & 0x8000U) {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

size_t cobs_encode(const uint8_t *src, size_t len, uint8_t *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0U || (!src && len > 0U)) {
        return 0U;
    }

    size_t  code_idx = 0U;
    size_t  write_idx = 1U;
    uint8_t code = 1U;

    for (size_t i = 0U; i < len; ++i) {
        if (src[i] == 0U) {
            dst[code_idx] = code;
            code_idx      = write_idx++;
            if (code_idx >= dst_cap) {
                return 0U;
            }
            code = 1U;
        } else {
            if (write_idx >= dst_cap) {
                return 0U;
            }
            dst[write_idx++] = src[i];
            code++;
            if (code == 0xFFU) {
                dst[code_idx] = code;
                code_idx      = write_idx++;
                if (code_idx >= dst_cap && (i + 1U) < len) {
                    return 0U;
                }
                code = 1U;
                if ((i + 1U) == len) {
                    /* Exact 254-byte non-zero block ends frame without trailing header. */
                    return write_idx - 1U;
                }
            }
        }
    }

    dst[code_idx] = code;
    return write_idx;
}

size_t cobs_decode(const uint8_t *src, size_t len, uint8_t *dst, size_t dst_cap) {
    if (!src || !dst || len == 0U) {
        return 0U;
    }

    size_t read_idx  = 0U;
    size_t write_idx = 0U;

    while (read_idx < len) {
        uint8_t code = src[read_idx++];
        if (code == 0U) {
            return 0U;
        }

        size_t copy_len = (size_t)code - 1U;
        if (read_idx + copy_len > len) {
            return 0U;
        }

        for (size_t j = 0U; j < copy_len; ++j) {
            uint8_t b = src[read_idx++];
            if (b == 0U) {
                return 0U;
            }
            if (write_idx >= dst_cap) {
                return 0U;
            }
            dst[write_idx++] = b;
        }

        if (code < 0xFFU && read_idx < len) {
            if (write_idx >= dst_cap) {
                return 0U;
            }
            dst[write_idx++] = 0U;
        }
    }

    return write_idx;
}

size_t tlm_packet_encode_wire(
    uint8_t        type,
    uint8_t        flags,
    uint16_t       seq,
    const uint8_t *payload,
    uint16_t       payload_len,
    uint8_t       *wire_out,
    size_t         wire_cap
) {
    if (!wire_out || payload_len > TLM_MAX_PAYLOAD || (!payload && payload_len > 0U)) {
        return 0U;
    }

    uint8_t raw[TLM_MAX_RAW];
    raw[0] = type;
    raw[1] = flags;
    raw[2] = (uint8_t)(seq >> 8);
    raw[3] = (uint8_t)(seq & 0xFFU);
    raw[4] = (uint8_t)(payload_len >> 8);
    raw[5] = (uint8_t)(payload_len & 0xFFU);
    if (payload_len > 0U) {
        memcpy(&raw[TLM_HDR_SIZE], payload, payload_len);
    }

    size_t   body_len = TLM_HDR_SIZE + (size_t)payload_len;
    uint16_t crc      = crc16_ccitt(raw, body_len);
    raw[body_len]     = (uint8_t)(crc >> 8);
    raw[body_len + 1U] = (uint8_t)(crc & 0xFFU);

    if (wire_cap < 2U) {
        return 0U;
    }
    size_t enc_len = cobs_encode(raw, body_len + TLM_CRC_SIZE, wire_out, wire_cap - 1U);
    if (enc_len == 0U) {
        return 0U;
    }

    wire_out[enc_len] = 0x00U;
    return enc_len + 1U;
}

int tlm_packet_decode_wire(const uint8_t *cobs_frame, size_t frame_len, tlm_packet_t *pkt_out) {
    if (!cobs_frame || !pkt_out || frame_len == 0U) {
        return -1;
    }

    uint8_t raw[TLM_MAX_RAW];
    size_t  raw_len = cobs_decode(cobs_frame, frame_len, raw, sizeof(raw));
    if (raw_len < (TLM_HDR_SIZE + TLM_CRC_SIZE)) {
        return -1;
    }

    uint16_t payload_len = (uint16_t)(((uint16_t)raw[4] << 8) | raw[5]);
    if (payload_len > TLM_MAX_PAYLOAD || raw_len != (TLM_HDR_SIZE + (size_t)payload_len + TLM_CRC_SIZE)) {
        return -2;
    }

    size_t   body_len = TLM_HDR_SIZE + (size_t)payload_len;
    uint16_t got_crc  = (uint16_t)(((uint16_t)raw[body_len] << 8) | raw[body_len + 1U]);
    uint16_t exp_crc  = crc16_ccitt(raw, body_len);
    if (got_crc != exp_crc) {
        return -2;
    }

    pkt_out->type        = raw[0];
    pkt_out->flags       = raw[1];
    pkt_out->seq         = (uint16_t)(((uint16_t)raw[2] << 8) | raw[3]);
    pkt_out->payload_len = payload_len;
    if (payload_len > 0U) {
        memcpy(pkt_out->payload, &raw[TLM_HDR_SIZE], payload_len);
    }
    return 0;
}
