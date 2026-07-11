/**
 * @file    main.c
 * @brief   测试主入口 —— 聚合所有测试组 runner
 *
 * 编译:
 *   gcc -Wall -Wextra -std=c99 -O2 \
 *       tests/test_internals.c tests/test_harness.c tests/test_fixture.c \
 *       tests/test_crc.c tests/test_id_codec.c tests/test_tail.c \
 *       tests/test_init.c tests/test_tx_single.c tests/test_tx_multi.c \
 *       tests/test_tx_tid.c tests/test_rx_single.c tests/test_rx_multi.c \
 *       tests/test_rx_service.c tests/test_service_match.c \
 *       tests/test_subscribe.c tests/test_session_table.c \
 *       tests/test_poll_timeout.c tests/test_concurrency.c \
 *       tests/test_interop.c tests/test_edge_input.c \
 *       tests/main.c -o tests/test && ./tests/test
 */

#include "test_harness.h"
#include <stdio.h>

/* 各组 runner 声明 */
void group_crc_runner(void);
void group_id_codec_runner(void);
void group_tail_runner(void);
void group_init_runner(void);
void group_tx_single_runner(void);
void group_tx_multi_runner(void);
void group_tx_tid_runner(void);
void group_rx_single_runner(void);
void group_rx_multi_runner(void);
void group_rx_service_runner(void);
void group_service_match_runner(void);
void group_subscribe_runner(void);
void group_session_table_runner(void);
void group_poll_timeout_runner(void);
void group_concurrency_runner(void);
void group_interop_runner(void);
void group_edge_input_runner(void);
void group_interleaved_runner(void);

int main(void)
{
    printf("############ can_protocol 全覆盖测试 ############\n");

    group_crc_runner();
    group_id_codec_runner();
    group_tail_runner();
    group_init_runner();
    group_tx_single_runner();
    group_tx_multi_runner();
    group_tx_tid_runner();
    group_rx_single_runner();
    group_rx_multi_runner();
    group_rx_service_runner();
    group_service_match_runner();
    group_subscribe_runner();
    group_session_table_runner();
    group_poll_timeout_runner();
    group_concurrency_runner();
    group_interop_runner();
    group_edge_input_runner();
    group_interleaved_runner();

    return test_summary();
}
