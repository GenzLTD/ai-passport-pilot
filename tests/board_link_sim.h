/*
 * 板间链路的主机仿真信道：确定性丢包、重复与延迟。
 *
 * 借鉴 limited-rps 的 tests/test_kj_sim_hub.c 的做法：每一跳都可能丢包、重复，
 * 延迟带抖动因而会乱序。随机数是 xorshift32，同一 seed 必得同一序列，
 * 因此仿真结果是可复现的。
 *
 * 数据报里带结尾换行，接收端用 device_link 的分帧器切帧，
 * 仿真因此走的是真实帧路径，而不是直接塞字符串。
 */

#ifndef BOARD_LINK_SIM_H
#define BOARD_LINK_SIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board_link.h"

#define BL_SIM_MAX_PKTS 1024

typedef struct {
    uint32_t at; /* 到达时间 */
    uint32_t from;
    uint32_t to;
    uint32_t len;
    char data[BL_FRAME_MAX_BYTES + 1];
} bl_sim_pkt_t;

typedef struct {
    bl_sim_pkt_t pkts[BL_SIM_MAX_PKTS];
    int count;
    uint32_t rng;
    int loss_pct;
    int dup_pct;
    long sent;
    long dropped;
    long duplicated;
    long delivered;
    long overflow;
    int force_loss; /* >0：接下来的 force_loss 个数据报全部丢弃 */
    int force_dup;  /* >0：接下来的 force_dup 个数据报全部复制 */
} bl_sim_t;

void bl_sim_init(bl_sim_t *sim, uint32_t seed, int loss_pct, int dup_pct);

/* 强制接下来的 count 个数据报丢弃 / 复制，用于确定性地验证恢复机制 */
void bl_sim_force_loss(bl_sim_t *sim, int count);
void bl_sim_force_dup(bl_sim_t *sim, int count);

/* 发一个数据报：按概率丢弃、按概率复制，并加上带抖动的延迟 */
void bl_sim_send(bl_sim_t *sim, uint32_t now_ms, uint32_t from, uint32_t to,
                 const char *data, size_t len);

/* 取出一条已经到达（at <= now_ms）的数据报；没有则返回 false */
bool bl_sim_poll(bl_sim_t *sim, uint32_t now_ms, bl_sim_pkt_t *out);

#endif /* BOARD_LINK_SIM_H */
