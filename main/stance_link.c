// main/stance_link.c
// MOCK backend for the Stance Compass tap channel (spec section 4, phase P1).
//
// The peers here are local mock stand-ins, exactly like the consensus demo
// peers in identity_app.c. Replacing this file with a BLE (P2) or NFC (P3)
// backend must not require any change in the page logic.
#include "stance_link.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const char *short_id;
    uint16_t    question_id;
    stance_choice_t choice;
} mock_peer_t;

static const mock_peer_t MOCK_PEERS[] = {
    { "a1b2", 0u, STANCE_B },
    { "c3d4", 0u, STANCE_A },
    { "e5f6", 0u, STANCE_C },
};

static uint8_t s_peer_index;

uint8_t stance_link_peer_count(void)
{
    return (uint8_t)(sizeof(MOCK_PEERS) / sizeof(MOCK_PEERS[0]));
}

esp_err_t stance_link_request(uint8_t out_peer[STANCE_WIRE_SIZE],
                               char *out_label, size_t label_cap)
{
    if (out_peer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const mock_peer_t *peer = &MOCK_PEERS[s_peer_index];
    s_peer_index = (uint8_t)((s_peer_index + 1u) % stance_link_peer_count());

    uint32_t packed = 0u;
    if (!stance_short_id_pack(peer->short_id, &packed)) {
        return ESP_FAIL;
    }
    if (!stance_wire_encode(peer->question_id, peer->choice, packed, out_peer)) {
        return ESP_FAIL;
    }
    if (out_label != NULL && label_cap > 0u) {
        snprintf(out_label, label_cap, "%s", peer->short_id);
    }
    return ESP_OK;
}
