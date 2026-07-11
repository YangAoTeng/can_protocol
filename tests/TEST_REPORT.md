# 测试报告与缺陷清单

> 测试套件：`tests/`（自研轻量框架，115 个用例，17 个测试组）
> 运行方式见 [../README.md](../README.md)
> 状态：**全部缺陷已修复，115 用例 / 289 断言全通过 / 0 失败**

## 一、测试覆盖

- **用例数**：115
- **断言通过**：289
- **断言失败**：0（原 2 项缺陷已修复，见下"修复记录"）
- **测试组**：17 组（G1 CRC / G2 ID 编解码 / G3 Tail / G4 初始化 / G5 单帧发送 / G6 多帧分段 / G7 TID 管理 / G8 单帧接收 / G9 多帧重组 / G10 服务接收 / G11 服务匹配 / G12 订阅 / G13 会话表 / G14 超时老化 / G15 并发锁 / G16 互通性 / G17 异常输入）

覆盖维度：CRC 标准向量、ID 字段位精确、tail byte、初始化边界、单/多帧发送切片、CRC 布局、toggle 翻转、TID 回绕、端点表满、接收重组、CRC 篡改/丢帧/失序、会话老化、服务请求/响应配对、超时、取消、订阅表满、会话表驱逐、tick 回绕、临界区进出成对、互通字节布局、异常输入鲁棒性。

---

## 二、缺陷修复记录（2 项，已修复并回归通过）

### 缺陷 #1：`canp_init` 接受 node_id = 0（匿名值）— ✅ 已修复

- **严重程度**：中
- **复现测试**：`test_init.c::init_node_id_invalid`
- **现象**：`canp_init` 在 `node_id = 0` 时返回 `CANP_OK`，而 0 在协议中定义为匿名节点（`CANP_NODE_ID_ANONYMOUS`），不应作为本机合法节点 ID。
- **根因**：`can_protocol.c::canp_init` 只检查 `node_id > CANP_NODE_ID_MAX`，缺少下界检查，与 `canp_set_node_id`（检查 `< MIN`）行为不一致。
- **修复**：`can_protocol.c`
  ```c
  if (cfg->node_id < CANP_NODE_ID_MIN || cfg->node_id > CANP_NODE_ID_MAX)
      return CANP_ERR_PARAM;
  ```
- **回归**：`init_node_id_invalid` 现通过；`init_node_id_valid_bounds`（node_id=1/127）仍通过。

### 缺陷 #2：接收回调 `meta.priority` 恒为 0 — ✅ 已修复

- **严重程度**：中
- **复现测试**：`test_rx_single.c::rx_priority_field`（发送 priority=7，接收 `meta.priority` 得 0）
- **现象**：广播/服务消息的接收回调中，`meta->priority` 字段始终为 0，丢失了发送方填入的优先级信息。
- **根因**：三个分发函数均硬编码 `meta.priority = 0`，未从 29-bit CAN ID 的 `[28:24]` 提取。
- **修复**：
  - `can_protocol.h`：`canp_rx_session_t` 新增 `priority` 字段。
  - `can_protocol.c`：`canp_rx_feed` 从 `can_id >> 24 & 0x1F` 提取 priority，经 `canp_rx_handle`（新增参数）传入并记录到 session；三个 dispatch 函数改用 `s->priority` / 入参 priority 填充 `meta.priority`。
- **回归**：`rx_priority_field` 现通过；服务请求/响应的 priority 传递路径同步覆盖（G10 多帧服务响应重组路径）。

---

## 三、经测试验证正确的关键行为（无缺陷）

以下高风险点经测试验证**行为正确**，列出以供确认：

| 维度 | 验证结论 |
|------|----------|
| CRC-16-CCITT | 与标准向量 `"123456789"→0x29B1` 一致，可互通 |
| 29-bit ID 字段 | priority/msg_type/svc_type/req/dst/src/service-flag 位精确 |
| 单帧发送 | len=0/1/7 边界、DLC、tail、CAN ID 字段正确 |
| 多帧分段 | 首帧 CRC(lo/hi)+5B 布局、toggle 翻转序列、TID 一致、末帧 EOT |
| TID 管理 | 同端点递增、跨端点独立、32 回绕、表满报错 |
| 多帧重组 | 正常重组、CRC 篡改丢弃、toggle 失序丢弃、丢帧失败、256B 上限 |
| 服务匹配 | 请求-响应配对、错误 dst 忽略、超时 TIMEOUT、cancel 后不触发 |
| 会话表 | 槽复用、不同 TID 不混淆 |
| tick 回绕 | 32 位回绕下超时判定正确 |
| 临界区 | lock/unlock 进出成对、NULL 锁功能正常 |
| 异常输入 | dlc=0/9、NULL、未初始化、payload 超限均返回正确错误码不崩溃 |

---

## 四、已知限制（非缺陷，设计如此）

1. **会话表驱逐策略**：`canp_rx_alloc` 表满时优先驱逐"非 started"会话；若无非 started 会话则返回 NULL（新会话被丢弃）。测试 `session_eviction_when_full` 仅验证不崩溃，未深究驱逐公平性。
2. **多帧末帧恰好填满 7B**：如 len=40（首5+5×7=40），末帧 DLC=8 且 toggle 按规则翻转，行为正确，但属边界场景。
3. **CAN FD**：当前仅经典 CAN（DLC≤8），CAN FD 需扩展（已在 PORTING.md 说明）。

---

## 五、修复后回归

修复缺陷 #1、#2 后，重新编译运行结果：**115 用例 / 289 断言全通过 / 0 失败**。
旧的 deprecated 单文件自测同步通过（26/26），确认协议源码改动未破坏既有接口。
