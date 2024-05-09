/*
 * CnuasLink wire protocol - public header.
 * SPDX-License-Identifier: GPL-2.0-or-later OR MIT
 *
 * Wire format per docs/CnuasLink_Switch_Design.md §5.1:
 *
 *   +--------+------+------+----------+----------+--------+---------+
 *   | Magic  | Ver  | Type | Src GPU  | Dst GPU  | Length | Payload |
 *   |  2 B   | 1 B  | 1 B  |   2 B    |   2 B    |  4 B   |   N B   |
 *   +--------+------+------+----------+----------+--------+---------+
 *
 * All multi-byte fields are little-endian on the wire (matches host
 * byte order on x86_64; we will revisit for big-endian targets).
 */
#ifndef CNUASLINK_PROTO_H
#define CNUASLINK_PROTO_H

#include <stdint.h>

#define CNUASLINK_MAGIC          0x484C  /* "HL" */
#define CNUASLINK_VERSION        0x01

#define CNUASLINK_GPU_BROADCAST  0xFFFF
#define CNUASLINK_GPU_INVALID    0x0000

#define CNUASLINK_MAX_FRAME      (64u * 1024u)
#define CNUASLINK_HDR_SIZE       12u
#define CNUASLINK_MAX_PAYLOAD    (CNUASLINK_MAX_FRAME - CNUASLINK_HDR_SIZE)

enum cnuaslink_frame_type {
	CNUASLINK_TYPE_DATA               = 0x01,
	CNUASLINK_TYPE_DOORBELL           = 0x02,
	CNUASLINK_TYPE_ATOMIC             = 0x03,
	CNUASLINK_TYPE_COLLECTIVE_REDUCE  = 0x04,
	CNUASLINK_TYPE_COLLECTIVE_GATHER  = 0x05,
	CNUASLINK_TYPE_DISCOVERY          = 0x06,
	CNUASLINK_TYPE_LINK_KEEPALIVE     = 0x07,
};

#pragma pack(push, 1)
struct cnuaslink_hdr {
	uint16_t magic;
	uint8_t  version;
	uint8_t  type;
	uint16_t src_gpu;
	uint16_t dst_gpu;
	uint32_t length;
};
#pragma pack(pop)

/* Compile-time sanity check that the header is exactly 12 bytes. */
typedef char cnuaslink_hdr_size_check[(sizeof(struct cnuaslink_hdr) == CNUASLINK_HDR_SIZE) ? 1 : -1];

#endif
