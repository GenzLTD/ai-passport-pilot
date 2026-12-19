// components/consensus/include/consensus.h
// Minimal offline consensus scoring for the AI Passport identity badge.
// Pure C99, no ESP-IDF / LVGL dependency: unit-testable on the host.
//
// Concept ported from an internal web identity project (Layer 0 value/interest
// tags + progressive trust). No source code was copied; only the formulas and
// tag taxonomy are referenced.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CONSENSUS_TAG_COUNT 16u
#define CONSENSUS_TAG_NAMES_MAX 16u

typedef enum {
    CONSENSUS_LAYER_0 = 0,
    CONSENSUS_LAYER_1 = 1,
    CONSENSUS_LAYER_2 = 2,
} consensus_layer_t;

// 16 value tags and 16 interest tags are encoded as two bitmasks so a whole
// Layer-0 profile fits in 4 bytes and can travel inside a 144-byte NTAG213 NDEF.
typedef struct {
    uint32_t value_mask;
    uint32_t interest_mask;
} consensus_profile_t;

typedef struct {
    uint8_t score;            // 0..100, value/interest overlap + internal baseline
    uint8_t trust_depth;      // 0..100, consensus + mutual + explicit grant
    uint8_t visible_layer;    // 0|1|2
    uint8_t value_overlap;
    uint8_t interest_overlap;
    uint32_t common_values;
    uint32_t common_interests;
} consensus_result_t;

void consensus_profile_init(consensus_profile_t *profile);
bool consensus_profile_set_value(consensus_profile_t *profile, uint8_t tag_id);
bool consensus_profile_clear_value(consensus_profile_t *profile, uint8_t tag_id);
bool consensus_profile_set_interest(consensus_profile_t *profile, uint8_t tag_id);
bool consensus_profile_clear_interest(consensus_profile_t *profile, uint8_t tag_id);
bool consensus_profile_has_value(const consensus_profile_t *profile, uint8_t tag_id);
bool consensus_profile_has_interest(const consensus_profile_t *profile, uint8_t tag_id);

uint8_t consensus_popcount(uint32_t mask);

// Scoring rules (Iamgeek-style, simplified for a 3-button badge):
//   score   = min(value_overlap/3,1)*40 + min(interest_overlap/2,1)*30 + 30
//   trust   = score/2 + (mutual?30:0) + (explicit_grant?20:0), capped at 100
//   layer   = trust>=60 ? 2 : trust>=30 ? 1 : 0
// Note: the +30 baseline is kept for parity with the reference model. Do NOT
// present `score` to users as "30% match"; use common tags and layer instead.
consensus_result_t consensus_calculate(const consensus_profile_t *self,
                                       const consensus_profile_t *peer,
                                       bool mutual,
                                       bool explicit_grant);

const char *consensus_value_name(uint8_t tag_id);
const char *consensus_interest_name(uint8_t tag_id);
const char *consensus_layer_label(uint8_t layer);

#ifdef __cplusplus
}
#endif
