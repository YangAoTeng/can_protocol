/**
 * @file    test_internals.h
 * @brief   内部访问层 —— 为白盒测试暴露 can_protocol.c 的 static 函数
 *
 * 实现方式:在 test_internals.c 中 #include "../can_protocol.c" 一次,
 * 然后用非 static 包装器转发各 static 函数。
 *
 * 这样:
 *   - 不修改协议源码
 *   - 白盒测试可直接验证 CRC / tail / ID 编解码的精确位行为
 *   - 协议源码整体只编译一次(在 test_internals.c 内),避免重复定义
 */

#ifndef TEST_INTERNALS_H
#define TEST_INTERNALS_H

#include <stdint.h>

/* ---- CRC-16-CCITT(white-box) ---- */
uint16_t ti_crc16(const uint8_t *data, uint32_t len);

/* ---- Tail Byte 构造(white-box) ---- */
uint8_t ti_tail_make(uint8_t sot, uint8_t eot, uint8_t toggle, uint8_t tid);

/* ---- ID 编解码(white-box) ---- */
uint32_t ti_encode_broadcast_id(uint8_t priority, uint16_t msg_type_id, uint8_t src_node);
uint32_t ti_encode_service_id(uint8_t priority, uint8_t service_type_id,
                              uint8_t req_not_resp, uint8_t dst_node, uint8_t src_node);

/* ---- Tail Byte 字段位掩码(直接复用宏定义,便于测试解析) ---- */
#define TI_TAIL_SOT   (1u << 7)
#define TI_TAIL_EOT   (1u << 6)
#define TI_TAIL_TOGGLE (1u << 5)
#define TI_TAIL_TID_MASK 0x1Fu

#endif /* TEST_INTERNALS_H */
