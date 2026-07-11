/**
 * @file    example_app.c
 * @brief   应用示例 —— 演示广播收发 + 服务请求/响应的完整流程
 *
 * 假设节点 10 与节点 20 通信:
 *   - 节点 10 周期广播传感器数据(消息类型 0x100)
 *   - 节点 20 监听该广播,并提供服务(服务类型 0x40)
 *   - 节点 10 向节点 20 发起服务请求,异步等待响应
 */

#include "can_protocol.h"

extern canp_t *app_get_can(void);

/* ===================== 示例:发送方(节点 10) ===================== */

/* 服务响应到达回调 */
static void on_svc_response(const canp_service_meta_t *meta,
                            const uint8_t *payload, uint32_t len,
                            canp_status_t status, void *user)
{
    (void)user;
    if (status == CANP_STATUS_OK) {
        /* 收到响应,处理 payload... */
        (void)meta; (void)payload; (void)len;
    } else if (status == CANP_STATUS_TIMEOUT) {
        /* 等待响应超时 */
    }
}

/* 广播接收回调(若节点 10 也想监听别的广播) */
static void on_broadcast(const canp_broadcast_meta_t *meta,
                         const uint8_t *payload, uint32_t len, void *user)
{
    (void)user; (void)meta; (void)payload; (void)len;
}

/* 周期任务:广播传感器数据 + 发起服务请求 */
void node10_periodic(void)
{
    canp_t *can = app_get_can();
    uint8_t sensor[4] = {0x01, 0x02, 0x03, 0x04};

    /* 1) 广播(短数据,单帧) */
    canp_send_broadcast(can, CANP_PRIORITY_DEFAULT, 0x0100u, sensor, 4);

    /* 2) 大数据广播(>7B,自动多帧分段) */
    {
        uint8_t big[40];
        uint32_t i;
        for (i = 0; i < sizeof(big); ++i) big[i] = (uint8_t)i;
        canp_send_broadcast(can, CANP_PRIORITY_DEFAULT, 0x0101u, big, sizeof(big));
    }

    /* 3) 向节点 20 发起服务请求,等待响应(超时 500ms) */
    {
        uint8_t req[2] = {0xAA, 0x55};
        canp_send_service_request(can, CANP_PRIORITY_DEFAULT, 0x40u, 20u,
                                  req, 2, on_svc_response, NULL, 500u);
    }
}

/* ===================== 示例:服务提供方(节点 20) ===================== */

/* 收到服务请求:回读请求后回复响应 */
static void on_service_request(const canp_service_meta_t *meta,
                               const uint8_t *payload, uint32_t len, void *user)
{
    canp_t *can = (canp_t *)user;
    /* 构造响应数据 */
    uint8_t resp[8] = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7};
    (void)payload; (void)len;
    /* 回复响应(目标=请求方) */
    canp_send_service_response(can, CANP_PRIORITY_DEFAULT,
                               meta->service_type_id, meta->src_node,
                               resp, sizeof(resp));
}

void node20_setup(void)
{
    canp_t *can = app_get_can();
    /* 订阅广播 0x0100 */
    canp_subscribe_broadcast(can, 0x0100u, on_broadcast, NULL);
    /* 订阅服务 0x40 */
    canp_subscribe_service(can, 0x40u, on_service_request, can);
}
