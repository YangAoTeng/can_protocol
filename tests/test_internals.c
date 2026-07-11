/**
 * @file    test_internals.c
 * @brief   内部访问层实现 —— 在此 #include 协议源码,暴露 static 函数
 *
 * 注意:整个测试工程中,can_protocol.c 只在此处被 include 一次,
 * 其余测试文件通过 test_fixture.h 使用公共 API,避免符号重复定义。
 */

#include "test_internals.h"

/* 在此把协议源码整体纳入编译(含所有 static 函数) */
#include "../can_protocol.c"

/* 转发包装器 */
uint16_t ti_crc16(const uint8_t *data, uint32_t len)
{
    return canp_crc16(data, len);
}

uint8_t ti_tail_make(uint8_t sot, uint8_t eot, uint8_t toggle, uint8_t tid)
{
    return canp_tail_make(sot, eot, toggle, tid);
}

uint32_t ti_encode_broadcast_id(uint8_t priority, uint16_t msg_type_id, uint8_t src_node)
{
    return canp_encode_broadcast_id(priority, msg_type_id, src_node);
}

uint32_t ti_encode_service_id(uint8_t priority, uint8_t service_type_id,
                              uint8_t req_not_resp, uint8_t dst_node, uint8_t src_node)
{
    return canp_encode_service_id(priority, service_type_id, req_not_resp,
                                  dst_node, src_node);
}
