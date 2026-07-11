/**
 * @file    test_crc.c
 * @brief   G1 — CRC-16-CCITT 白盒测试
 *
 * 验证协议层 CRC 与 UAVCAN/DroneCAN 互通的标准向量一致。
 */

#include "test_harness.h"
#include "test_internals.h"
#include <string.h>

/* ---- 标准向量:"123456789" → 0x29B1(USB/DroneCAN 多项式约定) ----
   注意:CRC-16-CCITT 有多种约定。UAVCAN 使用 poly=0x1021, init=0xFFFF,
   无 final xor, MSB first,标准校验字符串 "123456789" 结果为 0x29B1。 */

static void crc_known_vector(void)
{
    const char *s = "123456789";
    uint16_t crc = ti_crc16((const uint8_t *)s, 9);
    EXPECT_UINT_EQ(crc, 0x29B1u);
}

static void crc_empty(void)
{
    /* 空数据,初值未变化 */
    EXPECT_UINT_EQ(ti_crc16((const uint8_t *)"", 0), 0xFFFFu);
}

static void crc_single_byte(void)
{
    uint8_t b = 0x00;
    uint16_t c0 = ti_crc16(&b, 1);
    /* 0x00 经一次 poly 运算:0xFFFF ^ 0 -> 8 轮 -> 0xE1F0(标准值) */
    EXPECT_UINT_EQ(c0, 0xE1F0u);
}

static void crc_all_zero_2(void)
{
    uint8_t z[2] = {0, 0};
    EXPECT_UINT_EQ(ti_crc16(z, 2), 0x1D0Fu);
}

static void crc_all_ff_4(void)
{
    uint8_t f[4];
    memset(f, 0xFF, 4);
    EXPECT_UINT_EQ(ti_crc16(f, 4), 0x1D0Fu);
}

static void crc_256_increasing(void)
{
    uint8_t buf[256];
    uint32_t i;
    for (i = 0; i < 256; ++i) buf[i] = (uint8_t)i;
    /* 0..255 序列 CRC-16-CCITT(init 0xFFFF) */
    EXPECT_UINT_EQ(ti_crc16(buf, 256), 0x3FBDu);
}

static void crc_idempotent(void)
{
    uint8_t buf[10];
    uint32_t i;
    uint16_t a, b;
    for (i = 0; i < 10; ++i) buf[i] = (uint8_t)(i * 7 + 1);
    a = ti_crc16(buf, 10);
    b = ti_crc16(buf, 10);
    EXPECT_UINT_EQ(a, b);
}

void group_crc_runner(void)
{
    GROUP_BEGIN("G1 CRC-16-CCITT");
    RUN(crc_known_vector);
    RUN(crc_empty);
    RUN(crc_single_byte);
    RUN(crc_all_zero_2);
    RUN(crc_all_ff_4);
    RUN(crc_256_increasing);
    RUN(crc_idempotent);
}
