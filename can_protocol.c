/**
 * @file    can_protocol.c
 * @brief   CAN 通信协议核心实现(纯协议层,UAVCAN v0 / DroneCAN 兼容)
 *
 * 内部组成:
 *   1. CRC-16-CCITT       —— 多帧 CRC 校验,与 DroneCAN 互通
 *   2. ID 编解码          —— 29-bit 扩展帧 ID 字段打包 / 拆解
 *   3. Tail Byte 工具     —— SOT / EOT / Toggle / TID
 *   4. 发送               —— 单帧 / 多帧分段,Transfer ID 管理
 *   5. 接收重组           —— 会话表,首帧取 CRC,末帧校验
 *   6. 服务匹配           —— 请求 / 响应配对,超时检测
 *
 * 所有硬件操作通过句柄内回调完成,本文件不含任何平台依赖。
 */

#include "can_protocol.h"

/* 简单的 NULL 判定(避免引入 <stddef.h>,某些极简工具链无之) */
#ifndef NULL
#define NULL ((void *)0)
#endif

/* ==========================================================================
 * 1. CRC-16-CCITT (poly 0x1021, init 0xFFFF, no final xor, MSB first)
 *    与 UAVCAN v0 / DroneCAN 多帧 CRC 完全一致,可互通。
 * ========================================================================== */

static uint16_t canp_crc16(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0xFFFFu;
    uint32_t i;
    for (i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        uint8_t b;
        for (b = 0; b < 8; ++b) {
            if (crc & 0x8000u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

/* ==========================================================================
 * 2. ID 编解码
 *
 *  广播(Service=0):
 *    [28:24] Priority(5) | [23:8] MsgTypeID(16) | [7] 0 | [6:0] SrcNode(7)
 *
 *  服务(Service=1):
 *    [28:24] Priority(5) | [23:16] SvcTypeID(8) | [15] ReqNResp(1)
 *    | [14:8] DstNode(7)  | [7] 1 | [6:0] SrcNode(7)
 * ========================================================================== */

static uint32_t canp_encode_broadcast_id(uint8_t priority, uint16_t msg_type_id,
                                         uint8_t src_node)
{
    return (((uint32_t)priority       & 0x1Fu) << 24)
         | (((uint32_t)msg_type_id    & 0xFFFFu) << 8)
         | (((uint32_t)0u)            << 7)               /* service=0 */
         | ((uint32_t)src_node        & 0x7Fu);
}

static uint32_t canp_encode_service_id(uint8_t priority, uint8_t service_type_id,
                                       uint8_t req_not_resp, uint8_t dst_node,
                                       uint8_t src_node)
{
    return (((uint32_t)priority        & 0x1Fu) << 24)
         | (((uint32_t)service_type_id & 0xFFu) << 16)
         | (((uint32_t)(req_not_resp ? 1u : 0u)) << 15)
         | (((uint32_t)dst_node        & 0x7Fu) << 8)
         | (((uint32_t)1u)             << 7)               /* service=1 */
         | ((uint32_t)src_node         & 0x7Fu);
}

static void canp_decode_id(uint32_t can_id, uint8_t *is_service)
{
    *is_service = (uint8_t)((can_id >> 7) & 1u);
}

/* ==========================================================================
 * 3. Tail Byte 工具
 * ========================================================================== */

static inline uint8_t canp_tail_make(uint8_t sot, uint8_t eot, uint8_t toggle,
                                     uint8_t tid)
{
    return (uint8_t)((sot ? CANP_TAIL_SOT : 0u)
                   | (eot ? CANP_TAIL_EOT : 0u)
                   | (toggle ? CANP_TAIL_TOGGLE : 0u)
                   | (tid & CANP_TAIL_TID_MASK));
}

/* ==========================================================================
 * 4. 临界区封装
 * ========================================================================== */

static void canp_lock(canp_t *h)
{
    if (h->cfg.hw_lock)   h->cfg.hw_lock(h->cfg.user);
}
static void canp_unlock(canp_t *h)
{
    if (h->cfg.hw_unlock) h->cfg.hw_unlock(h->cfg.user);
}

/* ==========================================================================
 * 5. 发送端点(TID 计数器)管理
 * ========================================================================== */

static canp_tx_endpoint_t *canp_tx_find(canp_t *h, uint8_t is_service,
                                        uint16_t type_id, uint8_t peer)
{
    uint32_t i;
    for (i = 0; i < CANP_TX_ENDPOINT_SLOTS; ++i) {
        canp_tx_endpoint_t *e = &h->tx_endpoints[i];
        if (e->in_use && e->is_service == is_service
            && e->type_id == type_id && e->peer_node == peer) {
            return e;
        }
    }
    return NULL;
}

static canp_tx_endpoint_t *canp_tx_acquire(canp_t *h, uint8_t is_service,
                                           uint16_t type_id, uint8_t peer)
{
    canp_tx_endpoint_t *e = canp_tx_find(h, is_service, type_id, peer);
    uint32_t i;
    if (e) return e;
    for (i = 0; i < CANP_TX_ENDPOINT_SLOTS; ++i) {
        if (!h->tx_endpoints[i].in_use) {
            e = &h->tx_endpoints[i];
            e->in_use = 1;
            e->is_service = is_service;
            e->type_id = type_id;
            e->peer_node = peer;
            e->tid = 0;
            return e;
        }
    }
    return NULL;
}

/* ==========================================================================
 * 6. 发送:单帧 / 多帧分段
 * ========================================================================== */

/**
 * @brief 发送一个完整 transfer(自动单 / 多帧)
 *
 * @param base_id   已编码好的 29-bit CAN ID(不含 tail;tail 由本函数填)
 * @param data      原始负载
 * @param len       负载长度
 * @param tid_slot  返回本 transfer 使用的 TID(用于服务匹配 / 测试)
 */
static int canp_send_transfer(canp_t *h, uint32_t base_id,
                              const uint8_t *data, uint32_t len,
                              uint8_t *tid_slot)
{
    uint8_t tid = *tid_slot;
    uint8_t frame[CANP_FRAME_DLC_MAX];
    uint8_t toggle = 0;
    int rc;
    uint32_t offset = 0;

    /* 允许 data 为 NULL 且 len==0 */
    if (len == 0) {
        /* 仅 tail 的单帧 */
        frame[0] = canp_tail_make(1, 1, 0, tid);
        rc = h->cfg.hw_send(base_id, 1u, frame, 1u, h->cfg.user);
        if (rc != 0) return CANP_ERR_HW;
        return CANP_OK;
    }

    if (len <= CANP_SINGLE_MAX) {
        /* ---- 单帧 ---- */
        uint8_t dlc = (uint8_t)len + 1u;
        uint32_t i;
        for (i = 0; i < len; ++i) frame[i] = data[i];
        frame[len] = canp_tail_make(1, 1, 0, tid);
        rc = h->cfg.hw_send(base_id, 1u, frame, dlc, h->cfg.user);
        if (rc != 0) return CANP_ERR_HW;
        return CANP_OK;
    }

    /* ---- 多帧 ---- */
    /* 首帧:CRC(2B) + 5B data + tail */
    {
        uint16_t crc = canp_crc16(data, len);
        frame[0] = (uint8_t)(crc & 0xFFu);          /* CRC 低字节在前 */
        frame[1] = (uint8_t)((crc >> 8) & 0xFFu);
        {
            uint32_t i;
            for (i = 0; i < CANP_MULTI_FIRST_DATA; ++i)
                frame[2 + i] = data[offset + i];
        }
        offset += CANP_MULTI_FIRST_DATA;
        frame[7] = canp_tail_make(1, 0, 0, tid);    /* SOT=1, EOT=0, toggle=0 */
        rc = h->cfg.hw_send(base_id, 1u, frame, 8u, h->cfg.user);
        if (rc != 0) return CANP_ERR_HW;
        toggle = 1;                                  /* 下一帧 toggle=1 */
    }

    /* 后续帧 */
    while (offset < len) {
        uint32_t remain = len - offset;
        uint8_t  data_cnt = (remain >= CANP_MULTI_MID_DATA) ? CANP_MULTI_MID_DATA
                                                            : (uint8_t)remain;
        uint8_t  dlc = (uint8_t)(data_cnt + 1u);
        uint8_t  is_last = (offset + data_cnt == len) ? 1u : 0u;
        uint32_t i;

        for (i = 0; i < data_cnt; ++i)
            frame[i] = data[offset + i];
        frame[data_cnt] = canp_tail_make(0, is_last, toggle, tid);
        rc = h->cfg.hw_send(base_id, 1u, frame, dlc, h->cfg.user);
        if (rc != 0) return CANP_ERR_HW;

        offset += data_cnt;
        toggle ^= 1u;
    }

    return CANP_OK;
}

int canp_send_broadcast(canp_t *h, uint8_t priority, uint16_t msg_type_id,
                        const uint8_t *data, uint32_t len)
{
    canp_tx_endpoint_t *ep;
    uint8_t tid;
    uint32_t base_id;
    int rc;

    if (!h || !h->initialized || !h->cfg.hw_send)
        return CANP_ERR_PARAM;
    if (len > CANP_MAX_PAYLOAD)
        return CANP_ERR_TOO_BIG;
    if (len > 0 && !data)
        return CANP_ERR_PARAM;

    canp_lock(h);
    ep = canp_tx_acquire(h, 0u, msg_type_id, 0u);
    if (!ep) { canp_unlock(h); return CANP_ERR_FULL; }
    tid = ep->tid;
    ep->tid = (uint8_t)((ep->tid + 1u) & CANP_TAIL_TID_MASK);
    canp_unlock(h);

    base_id = canp_encode_broadcast_id(priority, msg_type_id, h->cfg.node_id);

    rc = canp_send_transfer(h, base_id, data, len, &tid);
    return rc;
}

int canp_send_service_response(canp_t *h, uint8_t priority,
                               uint8_t service_type_id, uint8_t dst_node,
                               const uint8_t *data, uint32_t len)
{
    canp_tx_endpoint_t *ep;
    uint8_t tid;
    uint32_t base_id;
    int rc;

    if (!h || !h->initialized || !h->cfg.hw_send)
        return CANP_ERR_PARAM;
    if (len > CANP_MAX_PAYLOAD)
        return CANP_ERR_TOO_BIG;
    if (len > 0 && !data)
        return CANP_ERR_PARAM;

    canp_lock(h);
    ep = canp_tx_acquire(h, 1u, service_type_id, dst_node);
    if (!ep) { canp_unlock(h); return CANP_ERR_FULL; }
    tid = ep->tid;
    ep->tid = (uint8_t)((ep->tid + 1u) & CANP_TAIL_TID_MASK);
    canp_unlock(h);

    base_id = canp_encode_service_id(priority, service_type_id,
                                     0u /*response*/, dst_node, h->cfg.node_id);
    rc = canp_send_transfer(h, base_id, data, len, &tid);
    return rc;
}

/* ==========================================================================
 * 7. 接收重组会话表
 * ========================================================================== */

static uint32_t canp_now(canp_t *h)
{
    if (h->cfg.hw_now_ms) return h->cfg.hw_now_ms(h->cfg.user);
    return 0;
}

/**
 * 会话键匹配。广播:is_service=0,dst 忽略。服务:is_service=1,dst=本节点。
 */
static canp_rx_session_t *canp_rx_find(canp_t *h, uint8_t is_service,
                                       uint16_t type_id, uint8_t src,
                                       uint8_t dst, uint8_t is_request,
                                       uint8_t tid)
{
    uint32_t i;
    for (i = 0; i < CANP_RX_SESSION_SLOTS; ++i) {
        canp_rx_session_t *s = &h->rx_sessions[i];
        if (!s->in_use) continue;
        if (s->is_service != is_service) continue;
        if (s->type_id != type_id) continue;
        if (s->src_node != src) continue;
        if (is_service) {
            if (s->dst_node != dst) continue;
            if (s->is_request != is_request) continue;
        }
        if (s->tid != tid) continue;   /* 不同 transfer ID 视为新会话 */
        return s;
    }
    return NULL;
}

static canp_rx_session_t *canp_rx_alloc(canp_t *h)
{
    uint32_t i;
    /* 先找空闲;若无,驱逐最老的非 started 会话 */
    for (i = 0; i < CANP_RX_SESSION_SLOTS; ++i) {
        if (!h->rx_sessions[i].in_use) return &h->rx_sessions[i];
    }
    for (i = 0; i < CANP_RX_SESSION_SLOTS; ++i) {
        if (!h->rx_sessions[i].started) return &h->rx_sessions[i];
    }
    return NULL;
}

/* ==========================================================================
 * 8. 接收回调分发(transfer 完整后)
 * ========================================================================== */

static void canp_dispatch_broadcast(canp_t *h, const canp_rx_session_t *s)
{
    uint32_t i;
    canp_broadcast_meta_t meta;
    meta.priority    = s->priority;
    meta.msg_type_id = s->type_id;
    meta.src_node    = s->src_node;

    for (i = 0; i < CANP_SUB_BC_SLOTS; ++i) {
        if (h->sub_bc[i].in_use && h->sub_bc[i].type_id == s->type_id) {
            canp_on_broadcast_t cb = (canp_on_broadcast_t)h->sub_bc[i].cb;
            if (cb) cb(&meta, s->buf, s->len, h->sub_bc[i].user);
        }
    }
}

static void canp_dispatch_service_request(canp_t *h, const canp_rx_session_t *s)
{
    uint32_t i;
    canp_service_meta_t meta;
    meta.priority       = s->priority;
    meta.service_type_id= (uint8_t)s->type_id;
    meta.src_node       = s->src_node;
    meta.dst_node       = s->dst_node;

    for (i = 0; i < CANP_SUB_SVC_SLOTS; ++i) {
        if (h->sub_svc[i].in_use && h->sub_svc[i].type_id == s->type_id) {
            canp_on_service_request_t cb =
                (canp_on_service_request_t)h->sub_svc[i].cb;
            if (cb) cb(&meta, s->buf, s->len, h->sub_svc[i].user);
        }
    }
}

/**
 * @brief 服务响应到达:匹配 pending 请求并触发响应回调
 * @note  在锁内调用,但回调可能在锁内执行——用户回调应短小。
 */
static void canp_dispatch_service_response(canp_t *h, uint8_t priority,
                                           uint8_t service_type_id,
                                           uint8_t src_node,
                                           const uint8_t *payload, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < CANP_SVC_PENDING_SLOTS; ++i) {
        canp_svc_pending_t *p = &h->svc_pending[i];
        if (!p->in_use) continue;
        if (p->service_type_id == service_type_id && p->dst_node == src_node) {
            canp_service_meta_t meta;
            canp_on_service_response_t cb = p->cb;
            void *user = p->user;
            meta.priority        = priority;
            meta.service_type_id = service_type_id;
            meta.src_node        = src_node;
            meta.dst_node        = h->cfg.node_id;
            p->in_use = 0;   /* 销账 */
            if (cb) cb(&meta, payload, len, CANP_STATUS_OK, user);
            return;
        }
    }
    /* 无匹配 pending:响应无人等待,忽略 */
}

/* ==========================================================================
 * 9. 接收重组核心:处理单帧 / 多帧序列
 * ========================================================================== */

/**
 * @brief 处理已解码字段的单帧数据
 *
 * @param is_service   是否服务帧
 * @param type_id      消息/服务类型 ID
 * @param src          源节点
 * @param dst          目标节点(广播=0)
 * @param is_request   服务方向(广播=0)
 * @param payload      tail 之前的负载(单帧 / 多帧中的一帧)
 * @param plen         payload 长度
 * @param sot/eot/toggle/tid  tail 字段
 */
static void canp_rx_handle(canp_t *h, uint8_t is_service, uint16_t type_id,
                           uint8_t src, uint8_t dst, uint8_t is_request,
                           uint8_t priority,
                           const uint8_t *payload, uint8_t plen,
                           uint8_t sot, uint8_t eot, uint8_t toggle, uint8_t tid)
{
    canp_rx_session_t *s;

    /* 服务响应:直接匹配 pending,无需重组(响应也支持多帧,故仍走会话表)
       但为简化:响应通过同一会话机制重组,完成后匹配 pending */
    s = canp_rx_find(h, is_service, type_id, src, dst, is_request, tid);

    if (sot && eot) {
        /* ---- 单帧 transfer ---- */
        if (s) { s->in_use = 0; }    /* 旧会话作废,直接用本帧 */

        if (!is_service) {
            /* 广播单帧:直接分发 */
            canp_rx_session_t single;
            uint8_t i;
            single.type_id  = type_id;
            single.src_node = src;
            single.priority = priority;
            single.len      = plen;
            for (i = 0; i < plen; ++i) single.buf[i] = payload[i];
            canp_dispatch_broadcast(h, &single);
            return;
        }
        if (is_request) {
            /* 服务请求单帧 */
            canp_rx_session_t single;
            uint8_t i;
            single.type_id  = type_id;
            single.src_node = src;
            single.dst_node = dst;
            single.priority = priority;
            single.len      = plen;
            for (i = 0; i < plen; ++i) single.buf[i] = payload[i];
            canp_dispatch_service_request(h, &single);
            return;
        }
        /* 服务响应单帧:直接匹配 pending */
        canp_dispatch_service_response(h, priority, (uint8_t)type_id, src, payload, plen);
        return;
    }

    /* ---- 多帧序列 ---- */
    if (sot) {
        /* 首帧:必须含 2B CRC + 5B data */
        if (plen < 2u) return;
        if (s) {
            /* 同 TID 旧会话未完成:重启 */
            s->len = 0;
        } else {
            s = canp_rx_alloc(h);
            if (!s) return;
            s->in_use = 1;
            s->is_service = is_service;
            s->type_id = type_id;
            s->src_node = src;
            s->dst_node = dst;
            s->is_request = is_request;
            s->priority = priority;
            s->tid = tid;
            s->len = 0;
        }
        s->crc = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
        {
            uint8_t i;
            uint8_t d = (uint8_t)(plen - 2u);
            for (i = 0; i < d; ++i) s->buf[s->len++] = payload[2 + i];
        }
        s->started = 1;
        s->expect_toggle = 1;
        s->last_ms = canp_now(h);
        return;
    }

    /* 非首帧:必须存在活动会话 */
    if (!s || !s->started) return;

    if (toggle != s->expect_toggle) {
        s->in_use = 0;     /* toggle 失序,丢弃会话 */
        return;
    }
    if ((uint32_t)s->len + plen > CANP_MAX_PAYLOAD) {
        s->in_use = 0;
        return;
    }
    {
        uint8_t i;
        for (i = 0; i < plen; ++i) s->buf[s->len++] = payload[i];
    }
    s->last_ms = canp_now(h);

    if (eot) {
        /* 末帧:校验 CRC 并分发 */
        uint16_t calc = canp_crc16(s->buf, s->len);
        if (calc != s->crc) {
            s->in_use = 0;     /* CRC 错 */
            return;
        }
        if (!is_service) {
            canp_dispatch_broadcast(h, s);
        } else if (is_request) {
            canp_dispatch_service_request(h, s);
        } else {
            canp_dispatch_service_response(h, s->priority, (uint8_t)type_id,
                                           src, s->buf, s->len);
        }
        s->in_use = 0;
        return;
    }

    /* 中间帧:翻转期望 toggle */
    s->expect_toggle ^= 1u;
}

/* ==========================================================================
 * 10. RX 帧入口
 * ========================================================================== */

int canp_rx_feed(canp_t *h, uint32_t can_id, const uint8_t *data, uint8_t dlc)
{
    uint8_t is_service;
    uint8_t sot, eot, toggle, tid;
    const uint8_t *payload;
    uint8_t plen;

    if (!h || !h->initialized) return CANP_ERR_PARAM;
    if (!data || dlc == 0 || dlc > CANP_FRAME_DLC_MAX) return CANP_ERR_PARAM;

    canp_lock(h);

    canp_decode_id(can_id, &is_service);
    {
        uint8_t tail = data[dlc - 1u];
        sot    = (tail & CANP_TAIL_SOT) ? 1u : 0u;
        eot    = (tail & CANP_TAIL_EOT) ? 1u : 0u;
        toggle = (tail & CANP_TAIL_TOGGLE) ? 1u : 0u;
        tid    = tail & CANP_TAIL_TID_MASK;
    }
    payload = data;
    plen    = (uint8_t)(dlc - 1u);

    if (!is_service) {
        /* 广播 */
        uint8_t  pri = (uint8_t)((can_id >> 24) & 0x1Fu);
        uint8_t  src = (uint8_t)(can_id & 0x7Fu);
        uint16_t mti = (uint16_t)((can_id >> 8) & 0xFFFFu);
        canp_rx_handle(h, 0, mti, src, 0, 0, pri, payload, plen,
                       sot, eot, toggle, tid);
    } else {
        /* 服务 */
        uint8_t pri = (uint8_t)((can_id >> 24) & 0x1Fu);
        uint8_t src = (uint8_t)(can_id & 0x7Fu);
        uint8_t dst = (uint8_t)((can_id >> 8) & 0x7Fu);
        uint8_t req = (uint8_t)((can_id >> 15) & 1u);
        uint8_t sid = (uint8_t)((can_id >> 16) & 0xFFu);
        /* 仅处理发往本节点的服务帧 */
        if (dst != h->cfg.node_id) {
            canp_unlock(h);
            return CANP_OK;
        }
        canp_rx_handle(h, 1, sid, src, dst, req, pri, payload, plen,
                       sot, eot, toggle, tid);
    }

    canp_unlock(h);
    return CANP_OK;
}

/* ==========================================================================
 * 11. 服务请求发送 + pending 管理
 * ========================================================================== */

canp_req_token_t canp_send_service_request(canp_t *h, uint8_t priority,
                                           uint8_t service_type_id, uint8_t dst_node,
                                           const uint8_t *data, uint32_t len,
                                           canp_on_service_response_t on_response,
                                           void *resp_user, uint32_t timeout_ms)
{
    canp_tx_endpoint_t *ep;
    uint8_t tid;
    uint32_t base_id;
    int rc;
    int32_t token = CANP_TOKEN_INVALID;
    uint32_t slot;

    if (!h || !h->initialized || !h->cfg.hw_send)
        return CANP_TOKEN_INVALID;
    if (len > CANP_MAX_PAYLOAD)
        return CANP_TOKEN_INVALID;
    if (len > 0 && !data)
        return CANP_TOKEN_INVALID;

    canp_lock(h);
    ep = canp_tx_acquire(h, 1u, service_type_id, dst_node);
    if (!ep) { canp_unlock(h); return CANP_TOKEN_INVALID; }
    tid = ep->tid;
    ep->tid = (uint8_t)((ep->tid + 1u) & CANP_TAIL_TID_MASK);
    canp_unlock(h);

    base_id = canp_encode_service_id(priority, service_type_id,
                                     1u /*request*/, dst_node, h->cfg.node_id);
    rc = canp_send_transfer(h, base_id, data, len, &tid);
    if (rc != CANP_OK) return CANP_TOKEN_INVALID;

    /* 登记 pending(若需等待响应) */
    if (on_response && timeout_ms > 0u) {
        canp_lock(h);
        for (slot = 0; slot < CANP_SVC_PENDING_SLOTS; ++slot) {
            if (!h->svc_pending[slot].in_use) {
                h->svc_pending[slot].in_use          = 1;
                h->svc_pending[slot].service_type_id = service_type_id;
                h->svc_pending[slot].dst_node        = dst_node;
                h->svc_pending[slot].send_ms         = canp_now(h);
                h->svc_pending[slot].timeout_ms      = timeout_ms;
                h->svc_pending[slot].cb              = on_response;
                h->svc_pending[slot].user            = resp_user;
                h->svc_pending[slot].tid             = tid;
                token = (int32_t)slot;
                break;
            }
        }
        canp_unlock(h);
    }
    return token;
}

int canp_cancel_request(canp_t *h, canp_req_token_t token)
{
    if (!h || token < 0 || token >= (int32_t)CANP_SVC_PENDING_SLOTS)
        return CANP_ERR_PARAM;
    canp_lock(h);
    h->svc_pending[token].in_use = 0;
    canp_unlock(h);
    return CANP_OK;
}

/* ==========================================================================
 * 12. 周期任务:超时 / 会话老化
 * ========================================================================== */

void canp_poll(canp_t *h)
{
    uint32_t now;
    uint32_t i;
    if (!h || !h->initialized) return;
    now = canp_now(h);

    canp_lock(h);

    /* 服务请求超时 */
    for (i = 0; i < CANP_SVC_PENDING_SLOTS; ++i) {
        canp_svc_pending_t *p = &h->svc_pending[i];
        if (!p->in_use) continue;
        if ((now - p->send_ms) >= p->timeout_ms) {
            canp_service_meta_t meta;
            canp_on_service_response_t cb = p->cb;
            void *user = p->user;
            meta.priority        = 0;
            meta.service_type_id = p->service_type_id;
            meta.src_node        = p->dst_node;
            meta.dst_node        = h->cfg.node_id;
            p->in_use = 0;
            if (cb) cb(&meta, NULL, 0, CANP_STATUS_TIMEOUT, user);
        }
    }

    /* 多帧会话老化 */
    for (i = 0; i < CANP_RX_SESSION_SLOTS; ++i) {
        canp_rx_session_t *s = &h->rx_sessions[i];
        if (!s->in_use) continue;
        if ((now - s->last_ms) >= CANP_RX_SESSION_TIMEOUT_MS) {
            s->in_use = 0;
        }
    }

    canp_unlock(h);
}

/* ==========================================================================
 * 13. 订阅
 * ========================================================================== */

int canp_subscribe_broadcast(canp_t *h, uint16_t msg_type_id,
                             canp_on_broadcast_t cb, void *user)
{
    uint32_t i;
    if (!h || !cb) return CANP_ERR_PARAM;
    canp_lock(h);
    for (i = 0; i < CANP_SUB_BC_SLOTS; ++i) {
        if (h->sub_bc[i].in_use && h->sub_bc[i].type_id == msg_type_id) {
            h->sub_bc[i].cb = (void *)cb;
            h->sub_bc[i].user = user;
            canp_unlock(h);
            return CANP_OK;
        }
    }
    for (i = 0; i < CANP_SUB_BC_SLOTS; ++i) {
        if (!h->sub_bc[i].in_use) {
            h->sub_bc[i].in_use = 1;
            h->sub_bc[i].type_id = msg_type_id;
            h->sub_bc[i].is_service = 0;
            h->sub_bc[i].cb = (void *)cb;
            h->sub_bc[i].user = user;
            canp_unlock(h);
            return CANP_OK;
        }
    }
    canp_unlock(h);
    return CANP_ERR_FULL;
}

int canp_subscribe_service(canp_t *h, uint8_t service_type_id,
                           canp_on_service_request_t cb, void *user)
{
    uint32_t i;
    if (!h || !cb) return CANP_ERR_PARAM;
    canp_lock(h);
    for (i = 0; i < CANP_SUB_SVC_SLOTS; ++i) {
        if (h->sub_svc[i].in_use && h->sub_svc[i].type_id == service_type_id) {
            h->sub_svc[i].cb = (void *)cb;
            h->sub_svc[i].user = user;
            canp_unlock(h);
            return CANP_OK;
        }
    }
    for (i = 0; i < CANP_SUB_SVC_SLOTS; ++i) {
        if (!h->sub_svc[i].in_use) {
            h->sub_svc[i].in_use = 1;
            h->sub_svc[i].type_id = service_type_id;
            h->sub_svc[i].is_service = 1;
            h->sub_svc[i].cb = (void *)cb;
            h->sub_svc[i].user = user;
            canp_unlock(h);
            return CANP_OK;
        }
    }
    canp_unlock(h);
    return CANP_ERR_FULL;
}

/* ==========================================================================
 * 14. 初始化
 * ========================================================================== */

int canp_init(canp_t *h, const canp_config_t *cfg)
{
    uint32_t i;
    if (!h || !cfg) return CANP_ERR_PARAM;
    if (!cfg->hw_send || !cfg->hw_now_ms) return CANP_ERR_PARAM;
    if (cfg->node_id < CANP_NODE_ID_MIN || cfg->node_id > CANP_NODE_ID_MAX)
        return CANP_ERR_PARAM;

    h->cfg = *cfg;
    if (!h->cfg.hw_lock)   h->cfg.hw_lock   = NULL;
    if (!h->cfg.hw_unlock) h->cfg.hw_unlock = NULL;

    for (i = 0; i < CANP_TX_ENDPOINT_SLOTS; ++i) h->tx_endpoints[i].in_use = 0;
    for (i = 0; i < CANP_RX_SESSION_SLOTS; ++i)  h->rx_sessions[i].in_use  = 0;
    for (i = 0; i < CANP_SVC_PENDING_SLOTS; ++i) h->svc_pending[i].in_use  = 0;
    for (i = 0; i < CANP_SUB_BC_SLOTS; ++i)      h->sub_bc[i].in_use       = 0;
    for (i = 0; i < CANP_SUB_SVC_SLOTS; ++i)     h->sub_svc[i].in_use      = 0;

    h->initialized = 1;
    return CANP_OK;
}

int canp_set_node_id(canp_t *h, uint8_t node_id)
{
    if (!h) return CANP_ERR_PARAM;
    if (node_id < CANP_NODE_ID_MIN || node_id > CANP_NODE_ID_MAX)
        return CANP_ERR_PARAM;
    h->cfg.node_id = node_id;
    return CANP_OK;
}
