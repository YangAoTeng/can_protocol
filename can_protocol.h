/**
 * @file    can_protocol.h
 * @brief   CAN 通信协议库(纯协议层)—— UAVCAN v0 / DroneCAN 兼容
 *
 * 29-bit 扩展帧 CAN ID 编码,支持:
 *   - 广播消息(Broadcast,Service=0)
 *   - 服务消息(Service=1),含请求 / 响应
 *   - 单帧(<=7B 负载)与多帧(自动 CRC-16 + 分段 / 重组)
 *
 * 设计目标:与具体 MCU、CAN 控制器解耦。所有硬件相关操作(CAN 收发、
 * 时间基准、临界区、内存分配)通过回调注入,移植时只需在自己的平台
 * 文件里实现这些回调。风格与 soft_uart 一致。
 *
 * 仅依赖 <stdint.h>,可在裸机 / RTOS / 主机端通用。
 */

#ifndef CAN_PROTOCOL_H
#define CAN_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
 * 可调参数(移植时可在编译选项中覆盖)
 * ========================================================================== */

#ifndef CANP_MAX_PAYLOAD
#define CANP_MAX_PAYLOAD        256u   /**< 单次 transfer 最大负载字节数 */
#endif

#ifndef CANP_RX_SESSION_SLOTS
#define CANP_RX_SESSION_SLOTS   8u     /**< 接收重组会话槽数 */
#endif

#ifndef CANP_TX_ENDPOINT_SLOTS
#define CANP_TX_ENDPOINT_SLOTS  8u     /**< 发送端点(TID 计数器)槽数 */
#endif

#ifndef CANP_SVC_PENDING_SLOTS
#define CANP_SVC_PENDING_SLOTS  4u     /**< 未完成服务请求槽数 */
#endif

#ifndef CANP_SUB_BC_SLOTS
#define CANP_SUB_BC_SLOTS       8u     /**< 广播订阅槽数 */
#endif

#ifndef CANP_SUB_SVC_SLOTS
#define CANP_SUB_SVC_SLOTS      8u     /**< 服务订阅槽数 */
#endif

#ifndef CANP_RX_SESSION_TIMEOUT_MS
#define CANP_RX_SESSION_TIMEOUT_MS  100u   /**< 多帧重组间隙超时(ms) */
#endif

/* ==========================================================================
 * 常量与 ID 字段位定义
 * ========================================================================== */

/** 节点 ID 范围 */
#define CANP_NODE_ID_MIN        1u
#define CANP_NODE_ID_MAX        127u
#define CANP_NODE_ID_ANONYMOUS  0u      /**< 0 = 匿名(广播源) */

/** 默认优先级 */
#define CANP_PRIORITY_MAX       0u
#define CANP_PRIORITY_DEFAULT   4u
#define CANP_PRIORITY_MIN       31u

/** CAN 帧常量 */
#define CANP_FRAME_DLC_MAX      8u      /**< 经典 CAN 单帧最大字节数 */
#define CANP_SINGLE_MAX         7u      /**< 单帧最大负载(tail 占 1 字节) */
#define CANP_MULTI_FIRST_DATA   5u      /**< 多帧首帧数据(CRC 占 2B,tail 1B) */
#define CANP_MULTI_MID_DATA     7u      /**< 多帧中间帧数据(tail 1B) */

/* Tail Byte 字段位 */
#define CANP_TAIL_SOT           (1u << 7)   /**< Transfer Start */
#define CANP_TAIL_EOT           (1u << 6)   /**< Transfer End   */
#define CANP_TAIL_TOGGLE        (1u << 5)   /**< Toggle Bit     */
#define CANP_TAIL_TID_MASK      0x1Fu        /**< Transfer ID(5 位) */
#define CANP_TID_MAX            31u

/* ==========================================================================
 * 状态码
 * ========================================================================== */

typedef enum {
    CANP_OK             = 0,    /**< 成功 */
    CANP_ERR_PARAM      = -1,   /**< 参数无效 */
    CANP_ERR_STATE      = -2,   /**< 状态错误(未初始化等) */
    CANP_ERR_FULL       = -3,   /**< 表满(会话 / 订阅 / pending) */
    CANP_ERR_NOT_FOUND  = -4,   /**< 未找到 */
    CANP_ERR_TOO_BIG    = -5,   /**< 负载超过 CANP_MAX_PAYLOAD */
    CANP_ERR_HW         = -6    /**< 硬件发送失败 */
} canp_err_t;

/** transfer 接收结果(随回调返回) */
typedef enum {
    CANP_STATUS_OK          = 0,    /**< 正常完成 */
    CANP_STATUS_TIMEOUT     = 1,    /**< 服务请求等待响应超时 */
    CANP_STATUS_CRC_ERR     = 2,    /**< 多帧重组 CRC 校验失败 */
    CANP_STATUS_UNEXPECTED  = 3,    /**< toggle / 帧序非预期,会话被丢弃 */
    CANP_STATUS_OVERFLOW    = 4     /**< 负载超过 CANP_MAX_PAYLOAD */
} canp_status_t;

/* ==========================================================================
 * 平台回调函数指针类型(移植层注入)
 * ========================================================================== */

/**
 * @brief 发送一帧 CAN(协议层只产出 29-bit 扩展帧)
 * @param can_id  29-bit CAN ID
 * @param ide     1 = 扩展帧(本协议始终为 1)
 * @param data    帧数据(不含 CAN 控制器硬件部分)
 * @param dlc     数据长度 1..8
 * @param user    用户上下文
 * @retval 0 成功; 非 0 失败
 * @note  可在任务上下文调用。若在 ISR 中发送,需确保底层驱动支持。
 */
typedef int  (*canp_hw_send_t)(uint32_t can_id, uint8_t ide,
                               const uint8_t *data, uint8_t dlc, void *user);

/**
 * @brief 当前毫秒时间基准,用于服务超时与多帧会话老化
 * @note  必须单调递增,溢出回绕时由协议层正确处理。
 */
typedef uint32_t (*canp_hw_now_ms_t)(void *user);

/** @brief 进入临界区(保护会话表),可由关中断 / 互斥量实现 */
typedef void (*canp_hw_lock_t)(void *user);

/** @brief 退出临界区 */
typedef void (*canp_hw_unlock_t)(void *user);

/** @brief 可选内存分配(多帧重组缓冲)。为 NULL 时使用句柄内静态缓冲 */
typedef void *(*canp_alloc_t)(uint32_t size, void *user);

/** @brief 配合 canp_alloc_t 释放 */
typedef void (*canp_free_t)(void *p, void *user);

/* ==========================================================================
 * 配置结构体
 * ========================================================================== */

typedef struct {
    /* 必填硬件回调 */
    canp_hw_send_t       hw_send;        /**< CAN 发送 */
    canp_hw_now_ms_t     hw_now_ms;      /**< 毫秒时间基准 */
    canp_hw_lock_t       hw_lock;        /**< 临界区进入(NULL=无锁) */
    canp_hw_unlock_t     hw_unlock;      /**< 临界区退出(NULL=无锁) */

    /* 可选内存回调(NULL=使用句柄内静态缓冲) */
    canp_alloc_t         alloc;
    canp_free_t          free_fn;

    void                *user;           /**< 透传给所有回调的上下文 */

    uint8_t              node_id;        /**< 本机节点 ID 1..127 */
} canp_config_t;

/* ==========================================================================
 * 元信息结构(随回调传出)
 * ========================================================================== */

/** 广播消息元信息 */
typedef struct {
    uint8_t  priority;       /**< 优先级 */
    uint16_t msg_type_id;    /**< 消息类型 ID */
    uint8_t  src_node;       /**< 源节点 ID */
} canp_broadcast_meta_t;

/** 服务消息元信息 */
typedef struct {
    uint8_t  priority;       /**< 优先级 */
    uint8_t  service_type_id;/**< 服务类型 ID */
    uint8_t  src_node;       /**< 源节点 ID */
    uint8_t  dst_node;       /**< 目标节点 ID */
} canp_service_meta_t;

/* ==========================================================================
 * 回调类型
 * ========================================================================== */

/** 广播完整 transfer 接收回调 */
typedef void (*canp_on_broadcast_t)(const canp_broadcast_meta_t *meta,
                                    const uint8_t *payload, uint32_t len,
                                    void *user);

/** 服务请求接收回调(收到发往本节点的请求时触发,由用户回复响应) */
typedef void (*canp_on_service_request_t)(const canp_service_meta_t *meta,
                                          const uint8_t *payload, uint32_t len,
                                          void *user);

/**
 * @brief 服务响应(或超时)回调
 * @param status  CANP_STATUS_OK=收到响应; CANP_STATUS_TIMEOUT=超时
 */
typedef void (*canp_on_service_response_t)(const canp_service_meta_t *meta,
                                           const uint8_t *payload, uint32_t len,
                                           canp_status_t status, void *user);

/* ==========================================================================
 * 内部表项(对外可见,便于静态分配与调试)
 * ========================================================================== */

/** 发送端点:每个 (kind, type_id, peer) 维护一个 5 位 TID 计数器 */
typedef struct {
    uint8_t  in_use;
    uint8_t  is_service;     /**< 0=广播; 1=服务 */
    uint16_t type_id;        /**< 消息 / 服务类型 ID */
    uint8_t  peer_node;      /**< 目标节点(广播=0) */
    uint8_t  tid;            /**< 下一个 transfer 使用的 Transfer ID */
} canp_tx_endpoint_t;

/** 接收重组会话 */
typedef struct {
    uint8_t  in_use;
    uint8_t  is_service;
    uint16_t type_id;
    uint8_t  src_node;
    uint8_t  dst_node;       /**< 广播=0 */
    uint8_t  is_request;     /**< 服务方向(广播无意义) */
    uint8_t  priority;       /**< 取自 CAN ID [28:24],随回调回传 */
    uint8_t  tid;            /**< 本 transfer 的 TID */
    uint8_t  expect_toggle;  /**< 下一帧期望的 toggle */
    uint8_t  started;        /**< 是否已收到首帧 */
    uint16_t len;            /**< 已累计负载长度 */
    uint16_t crc;            /**< 首帧携带的 CRC16 */
    uint32_t last_ms;        /**< 最后活跃时间戳 */
    uint8_t  buf[CANP_MAX_PAYLOAD]; /**< 重组缓冲 */
} canp_rx_session_t;

/** 未完成服务请求 */
typedef struct {
    uint8_t  in_use;
    uint8_t  service_type_id;
    uint8_t  dst_node;
    uint32_t send_ms;
    uint32_t timeout_ms;
    canp_on_service_response_t cb;
    void    *user;
    uint8_t  tid;            /**< 用于匹配响应 */
} canp_svc_pending_t;

/** 订阅表项 */
typedef struct {
    uint8_t   in_use;
    uint16_t  type_id;
    void     *cb;            /**< 具体类型见 is_service */
    uint8_t   is_service;
    void     *user;
} canp_sub_t;

/* ==========================================================================
 * 句柄
 * ========================================================================== */

/**
 * @brief 协议句柄。一个句柄对应一个 CAN 节点实例。
 * @note  内部表项使用静态数组,大小由 CANP_*_SLOTS 宏控制。
 */
typedef struct {
    canp_config_t cfg;

    /* 发送端点表(TID 计数器) */
    canp_tx_endpoint_t  tx_endpoints[CANP_TX_ENDPOINT_SLOTS];

    /* 接收重组会话表 */
    canp_rx_session_t   rx_sessions[CANP_RX_SESSION_SLOTS];

    /* 未完成服务请求表 */
    canp_svc_pending_t  svc_pending[CANP_SVC_PENDING_SLOTS];

    /* 订阅表 */
    canp_sub_t          sub_bc [CANP_SUB_BC_SLOTS];
    canp_sub_t          sub_svc[CANP_SUB_SVC_SLOTS];

    uint8_t initialized;
} canp_t;

/* 服务请求令牌(可用于取消) */
typedef int32_t canp_req_token_t;
#define CANP_TOKEN_INVALID  (-1)

/* ==========================================================================
 * 公共 API
 * ========================================================================== */

/**
 * @brief  初始化句柄
 * @param  h    句柄
 * @param  cfg  配置(hw_send / hw_now_ms 必填,lock/unlock 可为 NULL)
 * @retval CANP_OK / CANP_ERR_PARAM
 */
int canp_init(canp_t *h, const canp_config_t *cfg);

/** @brief 设置 / 修改本机节点 ID(1..127) */
int canp_set_node_id(canp_t *h, uint8_t node_id);

/* ----------------------- 接收侧 ----------------------- */

/**
 * @brief 注入一帧已收到的 CAN 数据
 *
 * 由用户的 CAN RX ISR 或轮询函数调用。协议层据此完成单 / 多帧重组,
 * 并在 transfer 完整时触发已注册的回调。
 *
 * @note 线程安全:内部用 cfg.hw_lock / hw_unlock 保护,可在 ISR 中调用。
 */
int canp_rx_feed(canp_t *h, uint32_t can_id, const uint8_t *data, uint8_t dlc);

/**
 * @brief 周期任务
 *
 * 必须在任务上下文周期调用(建议 1..10ms)。负责:
 *   - 检测服务请求响应超时并回调 status=TIMEOUT
 *   - 清理超时的多帧重组会话(间隙超过 CANP_RX_SESSION_TIMEOUT_MS)
 *
 * @note 内部会触发用户回调,不要在更高级别中断中调用。
 */
void canp_poll(canp_t *h);

/* ----------------------- 发送侧 ----------------------- */

/**
 * @brief 发送广播消息(可单帧或多帧)
 * @retval CANP_OK / 错误码
 */
int canp_send_broadcast(canp_t *h, uint8_t priority, uint16_t msg_type_id,
                        const uint8_t *data, uint32_t len);

/**
 * @brief 发送服务请求并登记等待响应
 * @param  on_response  响应或超时回调(可为 NULL,则只发不等)
 * @param  resp_user    回调上下文
 * @param  timeout_ms   等待响应超时(0=不登记等待,只发一次)
 * @return token(>=0)用于 canp_cancel_request;失败返回 CANP_TOKEN_INVALID
 */
canp_req_token_t canp_send_service_request(canp_t *h, uint8_t priority,
                                           uint8_t service_type_id, uint8_t dst_node,
                                           const uint8_t *data, uint32_t len,
                                           canp_on_service_response_t on_response,
                                           void *resp_user, uint32_t timeout_ms);

/** @brief 发送服务响应 */
int canp_send_service_response(canp_t *h, uint8_t priority,
                               uint8_t service_type_id, uint8_t dst_node,
                               const uint8_t *data, uint32_t len);

/** @brief 取消未完成的服务请求(释放 pending 槽,不再触发超时回调) */
int canp_cancel_request(canp_t *h, canp_req_token_t token);

/* ----------------------- 订阅侧 ----------------------- */

/** @brief 订阅广播消息类型(收到完整 transfer 后回调) */
int canp_subscribe_broadcast(canp_t *h, uint16_t msg_type_id,
                             canp_on_broadcast_t cb, void *user);

/** @brief 订阅服务(收到发往本节点的请求时回调,用户再回复响应) */
int canp_subscribe_service(canp_t *h, uint8_t service_type_id,
                           canp_on_service_request_t cb, void *user);

/* ----------------------- 工具函数(可选,便于调试 / 解析) ----------------------- */

/** 解码 29-bit CAN ID 的 Service 标志位 */
static inline uint8_t canp_id_is_service(uint32_t can_id) {
    return (uint8_t)((can_id >> 7) & 1u);
}

#ifdef __cplusplus
}
#endif

#endif /* CAN_PROTOCOL_H */
