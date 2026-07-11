/**
 * @file    test_harness.c
 * @brief   自研轻量测试框架实现
 */

#include "test_harness.h"
#include <stdio.h>
#include <string.h>

test_stats_t g_stats = {0, 0, 0, "", ""};

void test_fail_record(const char *file, int line, const char *expr, const char *msg)
{
    g_stats.failed++;
    printf("  [FAIL] %s:%d  %s  -- %s\n", file, line, expr, msg ? msg : "");
}

void test_case_begin(const char *group, const char *name)
{
    (void)group;
    g_stats.cur_case = name;
    g_stats.cases_run++;
    printf("  • %s ... ", name);
}

void test_case_end(void)
{
    /* 简洁标记用例结束(用例内断言失败已打印 FAIL) */
    printf("done\n");
}

int test_summary(void)
{
    printf("\n==================== 测试汇总 ====================\n");
    printf("  用例数   : %u\n", g_stats.cases_run);
    printf("  通过断言 : %u\n", g_stats.passed);
    printf("  失败断言 : %u\n", g_stats.failed);
    printf("==================================================\n");
    return (g_stats.failed == 0) ? 0 : 1;
}
