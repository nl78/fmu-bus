#include <string.h>

#include "can_frame.h"

#include "test.h"

/*
 * Bits of CAN frames. The expected counts come from an independent reference (frames as strings of bits, CRC-15 by
 * polynomial division, then stuffing).
 */

static can_frame_bits_t bits_of(can_frame_type_t type, uint32_t id, bool ide, bool rtr, bool brs, bool esi,
                                const uint8_t *data, size_t length) {
    can_frame_t frame;
    can_frame_bits_t bits;

    memset(&frame, 0, sizeof(frame));
    frame.type = type;
    frame.id = id;
    frame.ide = ide;
    frame.rtr = rtr;
    frame.brs = brs;
    frame.esi = esi;
    frame.data = data;
    frame.data_length = length;
    can_frame_bits(&frame, &bits);
    return bits;
}


int test_can_frame_classical(void) {
    static const uint8_t counting[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    static const uint8_t zeros[8] = { 0 };
    static const uint8_t deadbeef[4] = { 0xDE, 0xAD, 0xBE, 0xEF };

    TEST_ASSERT_EQUAL_INT(109, bits_of(CAN_FRAME_CC, 0x123, false, false, false, false, counting, 8).nominal);
    TEST_ASSERT_EQUAL_INT(124, bits_of(CAN_FRAME_CC, 0x000, false, false, false, false, zeros, 8).nominal);
    TEST_ASSERT_EQUAL_INT(47, bits_of(CAN_FRAME_CC, 0x7FF, false, false, false, false, NULL, 0).nominal);
    TEST_ASSERT_EQUAL_INT(100, bits_of(CAN_FRAME_CC, 0x1ABCDEF0, true, false, false, false, deadbeef, 4).nominal);
    /* remote frame: DLC 4, no data */
    TEST_ASSERT_EQUAL_INT(46, bits_of(CAN_FRAME_CC, 0x100, false, true, false, false, NULL, 4).nominal);
    TEST_ASSERT_EQUAL_INT(0, bits_of(CAN_FRAME_CC, 0x123, false, false, false, false, counting, 8).data);
    return 0;
}


int test_can_frame_fd(void) {
    uint8_t counting[12];
    static const uint8_t zeros[64] = { 0 };
    uint8_t ones[20];
    can_frame_bits_t bits;

    for (int i = 0; i < 12; i += 1)
        counting[i] = (uint8_t)i;
    memset(ones, 0xFF, sizeof(ones));

    bits = bits_of(CAN_FRAME_FD, 0x123, false, false, true, false, counting, 12);
    TEST_ASSERT_EQUAL_INT(27, bits.nominal);
    TEST_ASSERT_EQUAL_INT(139, bits.data);
    bits = bits_of(CAN_FRAME_FD, 0x000, false, false, false, false, zeros, 64);     /* without BRS */
    TEST_ASSERT_EQUAL_INT(680, bits.nominal);
    TEST_ASSERT_EQUAL_INT(0, bits.data);
    bits = bits_of(CAN_FRAME_FD, 0x1234567, true, false, true, true, ones, 20);      /* CRC-21 */
    TEST_ASSERT_EQUAL_INT(47, bits.nominal);
    TEST_ASSERT_EQUAL_INT(229, bits.data);
    return 0;
}


int test_can_frame_rules(void) {
    can_frame_t frame;

    memset(&frame, 0, sizeof(frame));
    frame.type = CAN_FRAME_CC;
    frame.data_length = 9;
    TEST_ASSERT(!can_frame_valid(&frame));
    frame.data_length = 8;
    frame.id = 0x800;
    TEST_ASSERT(!can_frame_valid(&frame));          /* 12 bits in a standard identifier */
    frame.ide = true;
    TEST_ASSERT(can_frame_valid(&frame));
    frame.type = CAN_FRAME_FD;
    frame.data_length = 9;
    TEST_ASSERT(!can_frame_valid(&frame));
    frame.data_length = 48;
    TEST_ASSERT(can_frame_valid(&frame));
    frame.type = CAN_FRAME_XL;
    frame.data_length = 0;
    TEST_ASSERT(!can_frame_valid(&frame));
    frame.data_length = 2048;
    TEST_ASSERT(can_frame_valid(&frame));
    TEST_ASSERT_EQUAL_INT(15, can_fd_dlc(64));
    TEST_ASSERT_EQUAL_INT(-1, can_fd_dlc(13));

    /* arbitration: lower ID, then standard before extended of the same base ID, then data before remote */
    {
        can_frame_t a, b;
        memset(&a, 0, sizeof(a));
        memset(&b, 0, sizeof(b));
        a.id = 0x100;
        b.id = 0x101;
        TEST_ASSERT(can_frame_priority(&a) < can_frame_priority(&b));
        b.id = 0x100 << 18;
        b.ide = true;
        TEST_ASSERT(can_frame_priority(&a) < can_frame_priority(&b));
        a.rtr = true;
        TEST_ASSERT(can_frame_priority(&a) < can_frame_priority(&b));   /* RTR against SRR, then IDE */
        b = a;
        b.rtr = false;
        TEST_ASSERT(can_frame_priority(&b) < can_frame_priority(&a));
    }
    return 0;
}
