#include "board_link_sim.h"

#include <string.h>

static uint32_t sim_rng(bl_sim_t *sim)
{
    sim->rng ^= sim->rng << 13;
    sim->rng ^= sim->rng >> 17;
    sim->rng ^= sim->rng << 5;
    return sim->rng;
}

void bl_sim_init(bl_sim_t *sim, uint32_t seed, int loss_pct, int dup_pct)
{
    memset(sim, 0, sizeof(*sim));
    sim->rng = (seed != 0) ? seed : 0x12345678u;
    sim->loss_pct = loss_pct;
    sim->dup_pct = dup_pct;
}

void bl_sim_force_loss(bl_sim_t *sim, int count)
{
    sim->force_loss = count;
}

void bl_sim_force_dup(bl_sim_t *sim, int count)
{
    sim->force_dup = count;
}

static void sim_push(bl_sim_t *sim, uint32_t at, uint32_t from, uint32_t to,
                     const char *data, size_t len)
{
    if (sim->count >= BL_SIM_MAX_PKTS) {
        sim->overflow++;
        return;
    }
    bl_sim_pkt_t *pkt = &sim->pkts[sim->count++];
    pkt->at = at;
    pkt->from = from;
    pkt->to = to;
    pkt->len = (uint32_t)len;
    memcpy(pkt->data, data, len);
    pkt->data[len] = '\0';
}

void bl_sim_send(bl_sim_t *sim, uint32_t now_ms, uint32_t from, uint32_t to,
                 const char *data, size_t len)
{
    sim->sent++;

    bool drop = false;
    if (sim->force_loss > 0) {
        sim->force_loss--;
        drop = true;
    } else if ((int)(sim_rng(sim) % 100u) < sim->loss_pct) {
        drop = true;
    }
    if (drop) {
        sim->dropped++;
        return;
    }

    int copies = 1;
    if (sim->force_dup > 0) {
        sim->force_dup--;
        copies = 2;
    } else if ((int)(sim_rng(sim) % 100u) < sim->dup_pct) {
        copies = 2;
    }

    for (int i = 0; i < copies; i++) {
        /* 3~18 ms 抖动：同一发送方的包也会乱序 */
        uint32_t delay = 3u + (sim_rng(sim) % 16u);
        if ((sim_rng(sim) % 100u) < 2u) {
            delay += 150u;
        }
        sim_push(sim, now_ms + delay, from, to, data, len);
        if (copies == 2) {
            sim->duplicated++;
        }
    }
}

bool bl_sim_poll(bl_sim_t *sim, uint32_t now_ms, bl_sim_pkt_t *out)
{
    int best = -1;
    for (int i = 0; i < sim->count; i++) {
        if ((int32_t)(sim->pkts[i].at - now_ms) > 0) {
            continue;
        }
        if (best < 0 || (int32_t)(sim->pkts[i].at - sim->pkts[best].at) < 0) {
            best = i;
        }
    }
    if (best < 0) {
        return false;
    }
    *out = sim->pkts[best];
    sim->pkts[best] = sim->pkts[sim->count - 1];
    sim->count--;
    sim->delivered++;
    return true;
}
