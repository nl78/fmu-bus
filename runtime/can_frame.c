/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <string.h>

#include "can_frame.h"

/*
 * Frame formats of ISO 11898-1:
 * - Classical CAN: dynamic bit stuffing from the start of frame to the end of the CRC sequence (CRC-15 computed on
 *   the bits before stuffing), then CRC delimiter, ACK slot, ACK delimiter and 7 bits of end of frame.
 * - CAN FD: dynamic bit stuffing from the start of frame to the end of the data field, then the CRC field with its
 *   fixed stuff bits (stuff count of 4 bits, CRC-17 up to 16 bytes, CRC-21 above, one fixed stuff bit at its start and
 *   one after every 4 bits). The bits after BRS up to the end of the CRC field are at the data bit rate when BRS is set.
 * - CAN XL: dynamic bit stuffing in the arbitration field, then the data phase with a fixed stuff bit after every 10
 *   bits from the SDT field to the end of the frame CRC. The bits of the phase switching fields (ADS, DAS) are counted
 *   once, at the bit rate of the phase they lead to: an approximation of their exact timing.
 */

#define MAX_BITS    (1 + 32 + 4 + 8 * 64 + 32)

/* Count of the bits on the wire, with the dynamic stuff bits: a complementary bit after 5 bits of the same value. */
typedef struct {
    int         last;
    unsigned    run;
} stuffer_t;


static void stuffer_init(stuffer_t *stuffer) {
    stuffer->last = -1;
    stuffer->run = 0;
}


/* Add a bit, and its stuff bit if any, to *counter. */
static void stuffer_add(stuffer_t *stuffer, int bit, unsigned *counter) {
    *counter += 1;
    if (bit == stuffer->last)
        stuffer->run += 1;
    else {
        stuffer->last = bit;
        stuffer->run = 1;
    }
    if (stuffer->run == 5) {
        *counter += 1;
        stuffer->last = !bit;
        stuffer->run = 1;
    }
}


/* Bits before stuffing, most significant bit first. */
typedef struct {
    uint8_t     bits[MAX_BITS];
    unsigned    count;
} bit_buffer_t;


static void push(bit_buffer_t *buffer, uint32_t value, unsigned nb_bits) {
    for (unsigned i = nb_bits; i > 0; i -= 1)
        buffer->bits[buffer->count++] = (value >> (i - 1)) & 1;
}


static void push_data(bit_buffer_t *buffer, const uint8_t *data, size_t length) {
    for (size_t i = 0; i < length; i += 1)
        push(buffer, data[i], 8);
}


static uint16_t crc15(const bit_buffer_t *buffer) {
    uint16_t crc = 0;

    for (unsigned i = 0; i < buffer->count; i += 1) {
        const int next = buffer->bits[i] ^ ((crc >> 14) & 1);
        crc = (uint16_t)((crc << 1) & 0x7FFF);
        if (next)
            crc ^= 0x4599;
    }
    return crc;
}


static const uint8_t fd_lengths[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64 };


int can_fd_dlc(size_t data_length) {
    for (int dlc = 0; dlc < 16; dlc += 1) {
        if (fd_lengths[dlc] == data_length)
            return dlc;
    }
    return -1;
}


bool can_frame_valid(const can_frame_t *frame) {
    if (frame->id > (frame->ide ? 0x1FFFFFFFu : 0x7FFu))
        return false;
    switch (frame->type) {
    case CAN_FRAME_CC:
        return frame->data_length <= 8;
    case CAN_FRAME_FD:
        return can_fd_dlc(frame->data_length) >= 0;
    case CAN_FRAME_XL:
        return frame->data_length >= 1 && frame->data_length <= 2048;
    }
    return false;
}


/* Arbitration field until the IDE bit included. Standard: ID, RTR/RRS, IDE=0. Extended: base ID, SRR=1, IDE=1,
   extension, RTR/RRS. */
static void push_identifier(bit_buffer_t *buffer, const can_frame_t *frame, int rtr) {
    if (frame->ide) {
        push(buffer, frame->id >> 18, 11);
        push(buffer, 1, 1);                         /* SRR */
        push(buffer, 1, 1);                         /* IDE */
        push(buffer, frame->id & 0x3FFFF, 18);
        push(buffer, (uint32_t)rtr, 1);             /* RTR, or RRS */
    } else {
        push(buffer, frame->id, 11);
        push(buffer, (uint32_t)rtr, 1);             /* RTR, or RRS */
        push(buffer, 0, 1);                         /* IDE */
    }
}


static void cc_bits(const can_frame_t *frame, can_frame_bits_t *bits) {
    bit_buffer_t buffer;
    stuffer_t stuffer;
    const size_t data_bytes = frame->rtr ? 0 : frame->data_length;

    buffer.count = 0;
    push(&buffer, 0, 1);                            /* SOF */
    push_identifier(&buffer, frame, frame->rtr);
    if (frame->ide)
        push(&buffer, 0, 1);                        /* r1 */
    push(&buffer, 0, 1);                            /* r0 */
    push(&buffer, (uint32_t)frame->data_length, 4); /* DLC */
    push_data(&buffer, frame->data, data_bytes);
    push(&buffer, crc15(&buffer), 15);

    stuffer_init(&stuffer);
    bits->nominal = 0;
    bits->data = 0;
    for (unsigned i = 0; i < buffer.count; i += 1)
        stuffer_add(&stuffer, buffer.bits[i], &bits->nominal);
    bits->nominal += 1 + 1 + 1 + 7;                 /* CRC delimiter, ACK slot, ACK delimiter, EOF */
}


static void fd_bits(const can_frame_t *frame, can_frame_bits_t *bits) {
    bit_buffer_t buffer;
    stuffer_t stuffer;
    unsigned brs_position, crc_bits;
    unsigned *data_counter = frame->brs ? &bits->data : &bits->nominal;

    buffer.count = 0;
    push(&buffer, 0, 1);                            /* SOF */
    push_identifier(&buffer, frame, 0);             /* RRS = 0 */
    push(&buffer, 1, 1);                            /* FDF */
    push(&buffer, 0, 1);                            /* res */
    push(&buffer, frame->brs, 1);                   /* BRS */
    brs_position = buffer.count;
    push(&buffer, frame->esi, 1);                   /* ESI */
    push(&buffer, (uint32_t)can_fd_dlc(frame->data_length), 4);
    push_data(&buffer, frame->data, frame->data_length);

    stuffer_init(&stuffer);
    bits->nominal = 0;
    bits->data = 0;
    for (unsigned i = 0; i < buffer.count; i += 1)
        stuffer_add(&stuffer, buffer.bits[i], (i < brs_position) ? &bits->nominal : data_counter);

    crc_bits = (frame->data_length <= 16) ? 17 : 21;
    *data_counter += 4 + crc_bits + 1 + (4 + crc_bits) / 4;     /* stuff count, CRC, fixed stuff bits */
    bits->nominal += 1 + 1 + 1 + 7;                 /* CRC delimiter, ACK slot, ACK delimiter, EOF */
}


static void xl_bits(const can_frame_t *frame, can_frame_bits_t *bits) {
    bit_buffer_t buffer;
    stuffer_t stuffer;
    unsigned fixed;

    buffer.count = 0;
    push(&buffer, 0, 1);                            /* SOF */
    push_identifier(&buffer, frame, 0);             /* RRS = 0 */
    push(&buffer, 1, 1);                            /* FDF */
    push(&buffer, 1, 1);                            /* XLF */
    push(&buffer, 0, 1);                            /* resXL */

    stuffer_init(&stuffer);
    bits->nominal = 0;
    for (unsigned i = 0; i < buffer.count; i += 1)
        stuffer_add(&stuffer, buffer.bits[i], &bits->nominal);
    bits->nominal += 1;                             /* AL1 of ADS */

    /* SDT, SEC, DLC, SBC, PCRC, VCID, AF, data, FCRC */
    fixed = 8 + 1 + 11 + 3 + 13 + 8 + 32 + 8 * (unsigned)frame->data_length + 32;
    bits->data = 3                                  /* DH1, DH2, DL1 of ADS */
               + fixed + fixed / 10                 /* fixed stuff bits */
               + 4                                  /* FCP */
               + 1;                                 /* DAH of DAS */
    bits->nominal += 2 + 1 + 1 + 7;                 /* AH1, AL2 of DAS, ACK slot, ACK delimiter, EOF */
}


void can_frame_bits(const can_frame_t *frame, can_frame_bits_t *bits) {
    switch (frame->type) {
    case CAN_FRAME_CC:
        cc_bits(frame, bits);
        break;
    case CAN_FRAME_FD:
        fd_bits(frame, bits);
        break;
    case CAN_FRAME_XL:
        xl_bits(frame, bits);
        break;
    }
}


/* Arbitration: the lower value wins. Bits in the order of the wire: base ID (11), RTR or SRR, IDE, extension (18),
   RTR. A standard frame wins against an extended frame of the same base ID, a data frame against a remote frame. */
uint32_t can_frame_priority(const can_frame_t *frame) {
    const uint32_t rtr = (frame->type == CAN_FRAME_CC && frame->rtr) ? 1 : 0;

    if (frame->ide)
        return ((frame->id >> 18) << 21) | (1u << 20) | (1u << 19) | ((frame->id & 0x3FFFF) << 1) | rtr;
    return (frame->id << 21) | (rtr << 20);
}
