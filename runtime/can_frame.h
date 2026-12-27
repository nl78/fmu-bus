/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#ifndef CAN_FRAME_H
#define CAN_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Bits of a CAN, CAN FD or CAN XL frame on the wire, stuff bits included, to compute its transmission time.
 */

typedef enum {
    CAN_FRAME_CC,           /* Classical CAN */
    CAN_FRAME_FD,
    CAN_FRAME_XL
} can_frame_type_t;

typedef struct {
    can_frame_type_t    type;
    uint32_t            id;
    bool                ide;            /* extended (29-bit) identifier */
    bool                rtr;            /* Classical CAN remote frame */
    bool                brs;            /* CAN FD: bit rate switch */
    bool                esi;            /* CAN FD: error state indicator */
    uint8_t             sdt;            /* CAN XL: SDU type */
    bool                sec;            /* CAN XL: simple extended content */
    uint8_t             vcid;           /* CAN XL: virtual CAN network ID */
    uint32_t            af;             /* CAN XL: acceptance field */
    size_t              data_length;
    const uint8_t       *data;
} can_frame_t;

/* Bits from the start of frame to the end of the end of frame, without the intermission. */
typedef struct {
    unsigned            nominal;        /* at the nominal (arbitration) bit rate */
    unsigned            data;           /* at the data bit rate of CAN FD (with BRS) or CAN XL */
} can_frame_bits_t;

#define CAN_INTERMISSION_BITS   3

extern int can_fd_dlc(size_t data_length);
extern bool can_frame_valid(const can_frame_t *frame);
extern void can_frame_bits(const can_frame_t *frame, can_frame_bits_t *bits);
extern uint32_t can_frame_priority(const can_frame_t *frame);

#endif
