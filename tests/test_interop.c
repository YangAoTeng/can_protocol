/**
 * @file    test_interop.c
 * @brief   G16 — 与 UAVCAN v0 / DroneCAN 互通性验证
 *
 * 验证协议生成的帧字节布局符合 UAVCAN v0 规范,可与标准设备互通。
 * 关键点:
 *   - 单帧:tail = SOT|EOT|(TID&0x1F)
 *   - 多帧首帧:byte[0..1]=CRC, 末字节=tail(SOT=1)
 *   - CRC-16-CCITT 与标准一致(已在 G1 验证 0x29B1)
 *   - 29-bit ID 字段布局符合规范
 *
 * 参考:DroneCAN 规范的 transfer 编码示例。
 */

#include "test_harness.h"
#include "test_fixture.h"
#include "test_internals.h"
#include <string.h>

/* 规范字段位掩码(独立定义,交叉验证协议内部值) */
#define SPEC_SOT      (1u << 7)
#define SPEC_EOT      (1u << 6)
#define SPEC_TOGGLE   (1u << 5)
#define SPEC_TID_MSK  0x1Fu

static void setup(canp_t *can)
{
    vbus_reset(); g_mock_tick = 0;
    make_can(can, 10, 0);
}

static void interop_single_frame_tail_layout(void)
{
    /* DroneCAN 单帧:最后一字节必须是 tail,SOT=1 EOT=1 */
    canp_t can; setup(&can);
    uint8_t d[5] = {0x01, 0x02, 0x03, 0x04, 0x05};
    const vframe_t *f;
    canp_send_broadcast(&can, 4, 0x100, d, 5);
    f = vbus_frame(0);
    EXPECT_UINT_EQ(f->dlc, 6);   /* 5B data + tail */
    {
        uint8_t tail = f->data[5];
        EXPECT_TRUE((tail & SPEC_SOT) != 0);
        EXPECT_TRUE((tail & SPEC_EOT) != 0);
        EXPECT_TRUE((tail & SPEC_TOGGLE) == 0);   /* 单帧 toggle=0 */
    }
}

static void interop_multi_first_frame_crc_layout(void)
{
    /* DroneCAN 多帧首帧:byte[0]=CRC_lo, byte[1]=CRC_hi,
       byte[2..6]=data, byte[7]=tail(SOT=1, EOT=0, toggle=0) */
    canp_t can; setup(&can);
    uint8_t d[12]; uint32_t i;
    uint16_t crc;
    const vframe_t *f;
    for (i = 0; i < 12; ++i) d[i] = (uint8_t)(i * 2);
    crc = ti_crc16(d, 12);
    canp_send_broadcast(&can, 4, 0x100, d, 12);
    f = vbus_frame(0);
    EXPECT_UINT_EQ(f->dlc, 8);
    EXPECT_UINT_EQ(f->data[0], (uint8_t)(crc & 0xFF));       /* CRC_lo */
    EXPECT_UINT_EQ(f->data[1], (uint8_t)((crc >> 8) & 0xFF));/* CRC_hi */
    EXPECT_TRUE((f->data[7] & SPEC_SOT) != 0);   /* SOT=1 */
    EXPECT_TRUE((f->data[7] & SPEC_EOT) == 0);   /* EOT=0 */
    EXPECT_TRUE((f->data[7] & SPEC_TOGGLE) == 0);/* toggle=0 */
}

static void interop_29bit_id_within_range(void)
{
    /* 生成的 ID 必须落在 29-bit 范围内(bit28 及以下) */
    canp_t can; setup(&can);
    uint8_t d = 1;
    canp_send_broadcast(&can, 31, 0xFFFF, &d, 1);
    {
        const vframe_t *f = vbus_frame(0);
        EXPECT_TRUE(f->can_id < (1u << 29));   /* 严格小于 2^29 */
    }
}

static void interop_crc_known_vector_dronecan(void)
{
    /* DroneCAN/UAVCAN 多帧 CRC 使用 CRC-16-CCITT(init 0xFFFF),
       标准 "123456789" → 0x29B1。再次确认(与 G1 交叉)。 */
    EXPECT_UINT_EQ(ti_crc16((const uint8_t *)"123456789", 9), 0x29B1u);
}

static uint8_t g_got[CANP_MAX_PAYLOAD];
static uint32_t g_got_len;
static int g_got_hit;

static void interop_cb(const canp_broadcast_meta_t *m, const uint8_t *p,
                       uint32_t l, void *u)
{
    (void)m;(void)u; g_got_hit = 1; g_got_len = l;
    if (p && l <= CANP_MAX_PAYLOAD) memcpy(g_got, p, l);
}

static void interop_roundtrip_byte_identical(void)
{
    /* 两个独立实例:一个发,一个收,payload 字节级完全一致(互通基础) */
    canp_t tx, rx;
    uint8_t sent[50]; uint32_t i;
    vbus_reset(); g_mock_tick = 0; g_got_hit = 0;
    make_can(&tx, 10, 0);
    make_can(&rx, 20, 0);
    for (i = 0; i < 50; ++i) sent[i] = (uint8_t)(0x30 + i);

    canp_subscribe_broadcast(&rx, 0x150, interop_cb, NULL);
    canp_send_broadcast(&tx, 4, 0x150, sent, 50);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_got_hit);
    EXPECT_UINT_EQ(g_got_len, 50);
    EXPECT_MEM_EQ(g_got, sent, 50);
}

void group_interop_runner(void)
{
    GROUP_BEGIN("G16 互通性");
    RUN(interop_single_frame_tail_layout);
    RUN(interop_multi_first_frame_crc_layout);
    RUN(interop_29bit_id_within_range);
    RUN(interop_crc_known_vector_dronecan);
    RUN(interop_roundtrip_byte_identical);
}
