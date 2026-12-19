// components/consensus/src/consensus.c
#include "consensus.h"

static const char *const VALUE_NAMES[CONSENSUS_TAG_COUNT] = {
    "OPEN",    "HONEST",  "BUILD",   "LEARN",
    "FREEDOM", "CRAFT",   "TEAM",    "CALM",
    "RISK",    "SHARE",   "DEEP",    "PLAY",
    "GREEN",   "GLOBAL",  "SIMPLE",  "BRAVE",
};

static const char *const INTEREST_NAMES[CONSENSUS_TAG_COUNT] = {
    "AI",      "CODE",    "MUSIC",   "RUN",
    "READ",    "GAME",    "TRAVEL",  "PHOTO",
    "FOOD",    "CHESS",   "BIKE",    "ART",
    "STARTUP", "TEACH",   "WRITE",   "ROBOT",
};

void consensus_profile_init(consensus_profile_t *profile) {
    if (!profile) return;
    profile->value_mask = 0;
    profile->interest_mask = 0;
}

static bool set_bit(uint32_t *mask, uint8_t tag_id) {
    if (!mask || tag_id >= CONSENSUS_TAG_COUNT) return false;
    *mask |= (UINT32_C(1) << tag_id);
    return true;
}

static bool clear_bit(uint32_t *mask, uint8_t tag_id) {
    if (!mask || tag_id >= CONSENSUS_TAG_COUNT) return false;
    *mask &= ~(UINT32_C(1) << tag_id);
    return true;
}

static bool has_bit(uint32_t mask, uint8_t tag_id) {
    if (tag_id >= CONSENSUS_TAG_COUNT) return false;
    return (mask & (UINT32_C(1) << tag_id)) != 0;
}

bool consensus_profile_set_value(consensus_profile_t *profile, uint8_t tag_id) {
    return profile ? set_bit(&profile->value_mask, tag_id) : false;
}

bool consensus_profile_clear_value(consensus_profile_t *profile, uint8_t tag_id) {
    return profile ? clear_bit(&profile->value_mask, tag_id) : false;
}

bool consensus_profile_set_interest(consensus_profile_t *profile, uint8_t tag_id) {
    return profile ? set_bit(&profile->interest_mask, tag_id) : false;
}

bool consensus_profile_clear_interest(consensus_profile_t *profile, uint8_t tag_id) {
    return profile ? clear_bit(&profile->interest_mask, tag_id) : false;
}

bool consensus_profile_has_value(const consensus_profile_t *profile, uint8_t tag_id) {
    return profile ? has_bit(profile->value_mask, tag_id) : false;
}

bool consensus_profile_has_interest(const consensus_profile_t *profile, uint8_t tag_id) {
    return profile ? has_bit(profile->interest_mask, tag_id) : false;
}

uint8_t consensus_popcount(uint32_t mask) {
    uint8_t count = 0;
    while (mask) {
        mask &= (mask - 1);
        count++;
    }
    return count;
}

consensus_result_t consensus_calculate(const consensus_profile_t *self,
                                       const consensus_profile_t *peer,
                                       bool mutual,
                                       bool explicit_grant) {
    consensus_result_t out = {0};
    if (!self || !peer) return out;

    out.common_values = self->value_mask & peer->value_mask;
    out.common_interests = self->interest_mask & peer->interest_mask;
    out.value_overlap = consensus_popcount(out.common_values);
    out.interest_overlap = consensus_popcount(out.common_interests);

    const uint8_t value_score = out.value_overlap >= 3u
                              ? 40u : (uint8_t)(out.value_overlap * 40u / 3u);
    const uint8_t interest_score = out.interest_overlap >= 2u
                                 ? 30u : (uint8_t)(out.interest_overlap * 15u);

    uint16_t score = (uint16_t)value_score + interest_score + 30u;
    if (score > 100u) score = 100u;
    out.score = (uint8_t)score;

    uint16_t trust = (uint16_t)(score / 2u)
                   + (mutual ? 30u : 0u)
                   + (explicit_grant ? 20u : 0u);
    if (trust > 100u) trust = 100u;
    out.trust_depth = (uint8_t)trust;

    out.visible_layer = trust >= 60u ? CONSENSUS_LAYER_2
                      : trust >= 30u ? CONSENSUS_LAYER_1
                                     : CONSENSUS_LAYER_0;
    return out;
}

const char *consensus_value_name(uint8_t tag_id) {
    return tag_id < CONSENSUS_TAG_COUNT ? VALUE_NAMES[tag_id] : "?";
}

const char *consensus_interest_name(uint8_t tag_id) {
    return tag_id < CONSENSUS_TAG_COUNT ? INTEREST_NAMES[tag_id] : "?";
}

const char *consensus_layer_label(uint8_t layer) {
    switch (layer) {
        case CONSENSUS_LAYER_2: return "LAYER 2 / DEEP";
        case CONSENSUS_LAYER_1: return "LAYER 1 / CONNECT";
        default:                return "LAYER 0 / FIRST MEET";
    }
}
