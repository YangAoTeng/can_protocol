/**
 * @file    test_tail.c
 * @brief   G3 — Tail Byte 构造与解析白盒测试
 *
 * Tail Byte: [7]SOT | [6]EOT | [5]Toggle | [4:0]TransferID
 */

#include "test_harness.h"
#include "test_internals.h"

static void tail_single_frame(void)
{
    /* 单帧:SOT=1, EOT=1, Toggle=0 */
    uint8_t t = ti_tail_make(1, 1, 0, 5);
    EXPECT_UINT_EQ(t, TI_TAIL_SOT | TI_TAIL_EOT | 5);
}

static void tail_first_frame(void)
{
    /* 多帧首帧:SOT=1, EOT=0, Toggle=0 */
    uint8_t t = ti_tail_make(1, 0, 0, 3);
    EXPECT_UINT_EQ(t, TI_TAIL_SOT | 3);
}

static void tail_last_frame(void)
{
    /* 多帧末帧:SOT=0, EOT=1, Toggle 可变 */
    uint8_t t = ti_tail_make(0, 1, 1, 7);
    EXPECT_UINT_EQ(t, TI_TAIL_EOT | TI_TAIL_TOGGLE | 7);
}

static void tail_mid_frame_toggle(void)
{
    /* 中间帧:SOT=0, EOT=0 */
    uint8_t t0 = ti_tail_make(0, 0, 0, 9);
    uint8_t t1 = ti_tail_make(0, 0, 1, 9);
    EXPECT_UINT_EQ(t0, 9);
    EXPECT_UINT_EQ(t1, TI_TAIL_TOGGLE | 9);
}

static void tail_tid_mask(void)
{
    /* TID 5 位,输入 0xFF 应回绕到 0x1F */
    uint8_t t = ti_tail_make(0, 0, 0, 0xFF);
    EXPECT_UINT_EQ(t & TI_TAIL_TID_MASK, 0x1F);
}

static void tail_tid_max(void)
{
    uint8_t t = ti_tail_make(1, 1, 0, 31);
    EXPECT_UINT_EQ(t & TI_TAIL_TID_MASK, 31);
}

static void tail_parse_roundtrip(void)
{
    /* 构造后解析,各字段一致 */
    uint8_t t = ti_tail_make(1, 0, 1, 21);
    EXPECT_TRUE((t & TI_TAIL_SOT) != 0);
    EXPECT_TRUE((t & TI_TAIL_EOT) == 0);
    EXPECT_TRUE((t & TI_TAIL_TOGGLE) != 0);
    EXPECT_UINT_EQ(t & TI_TAIL_TID_MASK, 21);
}

void group_tail_runner(void)
{
    GROUP_BEGIN("G3 Tail Byte");
    RUN(tail_single_frame);
    RUN(tail_first_frame);
    RUN(tail_last_frame);
    RUN(tail_mid_frame_toggle);
    RUN(tail_tid_mask);
    RUN(tail_tid_max);
    RUN(tail_parse_roundtrip);
}
