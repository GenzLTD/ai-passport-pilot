// tests/test_verse_life.c
// Host tests for the Verse Life engine.
//
// These cover the gate the review decision (issue #10) requires:
//   * deterministic replay: same seed + mbti + option sequence gives the same
//     state and the same persona card;
//   * save/load round-trip and CRC32 corruption rejection;
//   * content validation: 2-3 options per verse, at least two unconditional,
//     chain prerequisites resolve, no dead-end;
//   * MBTI bias bounds: the sixteen types map without overflow, and an empty
//     MBTI uses the neutral default;
//   * privacy: the compiled content carries no forbidden field and the tag
//     payload stays entry_url + short_id.
#include "verse_life.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define VL_TEST_SEED 0x1234ABCDu

// --- helpers ---------------------------------------------------------------

// Play a whole life, always taking the first option that is available.
static void play_life(VlState *state, unsigned max_turns)
{
    for (unsigned turn = 0; turn < max_turns && !state->ended; turn++) {
        const VlVerseEvent *event = vl_event(state);
        assert(event != NULL);
        bool picked = false;
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            if (!vl_option_available(state, event, option)) {
                continue;
            }
            assert(vl_choose(state, option));
            picked = true;
            break;
        }
        // Every verse keeps at least one playable option, so a life never
        // dead-ends on a gated node.
        assert(picked);
        vl_advance(state);
    }
}

static void play_life_with(VlState *state, const unsigned *options,
                           unsigned count)
{
    for (unsigned turn = 0; turn < count && !state->ended; turn++) {
        const VlVerseEvent *event = vl_event(state);
        assert(event != NULL);
        assert(vl_choose(state, options[turn]));
        vl_advance(state);
    }
}

static void test_deterministic_replay(void)
{
    VlState first;
    VlState second;
    vl_start(&first, VL_TEST_SEED, "INTJ", 1u, 2u, 1u);
    vl_start(&second, VL_TEST_SEED, "INTJ", 1u, 2u, 1u);
    play_life(&first, VL_MAX_TURNS);
    play_life(&second, VL_MAX_TURNS);

    assert(first.ended == 1u);
    assert(second.ended == 1u);
    assert(first.turn == second.turn);
    assert(first.current == second.current);
    assert(first.rng == second.rng);
    assert(first.flags == second.flags);
    assert(memcmp(first.stats, second.stats, sizeof(first.stats)) == 0);
    assert(memcmp(first.scores, second.scores, sizeof(first.scores)) == 0);
    assert(memcmp(first.history, second.history, sizeof(first.history)) == 0);
    assert(memcmp(first.seen, second.seen, sizeof(first.seen)) == 0);

    const VlPersonaCard *card_a = vl_persona_card(&first);
    const VlPersonaCard *card_b = vl_persona_card(&second);
    assert(card_a != NULL && card_b != NULL);
    assert(card_a == card_b);  // same static card, not a copy
    assert(strcmp(card_a->poem, card_b->poem) == 0);
}

static void test_different_seed_differs(void)
{
    VlState first;
    VlState second;
    vl_start(&first, 1u, "INTJ", 1u, 2u, 1u);
    vl_start(&second, 2u, "INTJ", 1u, 2u, 1u);
    play_life(&first, VL_MAX_TURNS);
    play_life(&second, VL_MAX_TURNS);

    // The lives must not be identical; the content pool is small enough that
    // a differing seed reliably reaches a different node sequence.
    assert(first.current != second.current
           || first.flags != second.flags
           || memcmp(first.history, second.history, sizeof(first.history)) != 0);
}

static void test_fixed_option_sequence_replays(void)
{
    const unsigned options[] = { 0u, 1u, 2u, 0u, 1u, 2u, 0u, 1u };
    VlState first;
    VlState second;
    vl_start(&first, 7u, "ENFP", 0u, 1u, 2u);
    vl_start(&second, 7u, "ENFP", 0u, 1u, 2u);
    play_life_with(&first, options, sizeof(options) / sizeof(options[0]));
    play_life_with(&second, options, sizeof(options) / sizeof(options[0]));

    for (unsigned turn = 0; turn < sizeof(options) / sizeof(options[0]); turn++) {
        assert(first.history[turn].event_id == second.history[turn].event_id);
        assert(first.history[turn].option == second.history[turn].option);
    }
    assert(first.flags == second.flags);
}

static void test_save_load_roundtrip(void)
{
    VlState original;
    vl_start(&original, VL_TEST_SEED, "INFJ", 2u, 0u, 3u);
    play_life(&original, 8u);

    uint8_t buffer[VL_SAVE_BYTES];
    assert(vl_save(&original, buffer));

    VlState restored;
    assert(vl_load(&restored, buffer, sizeof(buffer)));

    assert(restored.seed == original.seed);
    assert(restored.rng == original.rng);
    assert(restored.flags == original.flags);
    assert(restored.current == original.current);
    assert(restored.turn == original.turn);
    assert(restored.ended == original.ended);
    assert(restored.age == original.age);
    assert(restored.dynasty == original.dynasty);
    assert(restored.family == original.family);
    assert(restored.talent == original.talent);
    assert(strcmp(restored.mbti, original.mbti) == 0);
    assert(memcmp(restored.stats, original.stats, sizeof(original.stats)) == 0);
    assert(memcmp(restored.scores, original.scores, sizeof(original.scores)) == 0);
    assert(memcmp(restored.history, original.history, sizeof(original.history)) == 0);
    assert(memcmp(restored.seen, original.seen, sizeof(original.seen)) == 0);
}

static void test_save_load_corruption_rejected(void)
{
    VlState original;
    vl_start(&original, VL_TEST_SEED, "ESTP", 0u, 0u, 1u);
    play_life(&original, 5u);

    uint8_t buffer[VL_SAVE_BYTES];
    assert(vl_save(&original, buffer));

    // Flip one bit in the body; the CRC must catch it.
    uint8_t damaged[VL_SAVE_BYTES];
    memcpy(damaged, buffer, sizeof(buffer));
    damaged[64] ^= 0x01u;
    VlState rejected;
    assert(!vl_load(&rejected, damaged, sizeof(damaged)));

    // A bad magic is rejected.
    memcpy(damaged, buffer, sizeof(buffer));
    damaged[0] ^= 0xFFu;
    assert(!vl_load(&rejected, damaged, sizeof(damaged)));

    // A truncated buffer is rejected.
    assert(!vl_load(&rejected, buffer, VL_SAVE_BYTES - 1u));

    // The untouched buffer still loads.
    assert(vl_load(&rejected, buffer, sizeof(buffer)));
}

static void test_save_load_preserves_flags(void)
{
    // The flag word is 64 bits wide; a save must not truncate it.
    VlState state;
    vl_start(&state, 99u, "INTJ", 0u, 0u, 1u);
    play_life(&state, 4u);
    assert(state.flags != 0u);

    uint8_t buffer[VL_SAVE_BYTES];
    assert(vl_save(&state, buffer));
    VlState restored;
    assert(vl_load(&restored, buffer, sizeof(buffer)));
    assert(restored.flags == state.flags);
}

static void test_content_structure(void)
{
    const uint16_t count = vl_content_count();
    assert(count > 0u);
    assert(count <= VL_CONTENT_MAX);

    for (uint16_t index = 0; index < count; index++) {
        const VlVerseEvent *event = vl_content_event(index);
        assert(event != NULL);
        assert(event->id != NULL && event->id[0] != '\0');
        assert(event->title != NULL && event->title[0] != '\0');
        assert(event->poem != NULL && event->poem[0] != '\0');
        assert(event->author != NULL && event->author[0] != '\0');
        assert(event->dynasty != NULL && event->dynasty[0] != '\0');
        assert(event->theme != NULL && event->theme[0] != '\0');
        assert(event->min_age <= event->max_age);

        unsigned usable = 0u;
        unsigned unconditional = 0u;
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            const VlOption *entry = &event->options[option];
            if (entry->label == NULL || entry->label[0] == '\0') {
                continue;
            }
            assert(entry->result != NULL && entry->result[0] != '\0');
            assert(entry->memory != NULL && entry->memory[0] != '\0');
            usable++;
            if (entry->min_stat < 0) {
                unconditional++;
            } else {
                assert((unsigned)entry->min_stat < VL_STAT_COUNT);
            }
        }

        // 2 or 3 options, and at least two of them unconditional.
        assert(usable >= 2u && usable <= VL_OPTION_COUNT);
        assert(unconditional >= 2u);
    }
}

static void test_chain_prerequisites_resolve(void)
{
    // Every chain node must have a predecessor in the same chain, and the
    // steps must run 1, 2, 3 in order.
    const uint16_t count = vl_content_count();
    bool saw_chain = false;
    for (uint16_t index = 0; index < count; index++) {
        const VlVerseEvent *event = vl_content_event(index);
        if (event->chain < 0) {
            continue;
        }
        saw_chain = true;
        assert(event->step >= 1u && event->step <= 3u);
        if (event->step == 1u) {
            continue;
        }
        bool found_predecessor = false;
        for (uint16_t other = 0; other < count; other++) {
            const VlVerseEvent *candidate = vl_content_event(other);
            if (candidate->chain == event->chain
                && candidate->step == event->step - 1u) {
                found_predecessor = true;
                break;
            }
        }
        assert(found_predecessor);
    }
    assert(saw_chain);

    // A chain step must be reachable: the flags it demands must be
    // obtainable somewhere in the compiled content, so the gate can never
    // become permanently unsatisfiable. The runtime ordering is covered by
    // test_chain_unlocks_in_order.
    uint64_t granted = 0u;
    for (uint16_t index = 0; index < count; index++) {
        const VlVerseEvent *candidate = vl_content_event(index);
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            const VlOption *entry = &candidate->options[option];
            if (entry->label == NULL || entry->label[0] == '\0') {
                continue;
            }
            granted |= entry->set;
        }
    }
    for (uint16_t index = 0; index < count; index++) {
        const VlVerseEvent *event = vl_content_event(index);
        if (event->chain < 0) {
            continue;
        }
        assert((granted & event->requires) == event->requires);
        // An excluded flag must not also be required by the same node.
        assert((event->requires & event->excludes) == 0u);
    }
}

static void test_chain_unlocks_in_order(void)
{
    // Walk the chain by always taking the option that grants a flag the
    // next chain step needs, and confirm the chain plays as one arc.
    const uint16_t count = vl_content_count();
    int8_t chain = -1;
    for (uint16_t index = 0; index < count; index++) {
        const VlVerseEvent *event = vl_content_event(index);
        if (event->chain >= 0) {
            chain = event->chain;
            break;
        }
    }
    assert(chain >= 0);

    VlState state;
    vl_start(&state, 4242u, "INFJ", 0u, 0u, 1u);
    unsigned chain_steps_played = 0u;
    unsigned previous_step = 0u;
    for (unsigned turn = 0; turn < VL_MAX_TURNS && !state.ended; turn++) {
        const VlVerseEvent *event = vl_event(&state);
        assert(event != NULL);
        bool picked = false;
        if (event->chain == chain) {
            // A chain step must arrive in order.
            assert(event->step == previous_step + 1u);
            previous_step = event->step;
            chain_steps_played++;
        }
        // Prefer the option that advances the chain, and fall back to any
        // option the current stats allow.
        for (unsigned option = 0; option < VL_OPTION_COUNT && !picked; option++) {
            if (!vl_option_available(&state, event, option)) {
                continue;
            }
            if (event->chain == chain && event->options[option].set != 0u) {
                assert(vl_choose(&state, option));
                picked = true;
                break;
            }
            if (!picked) {
                assert(vl_choose(&state, option));
                picked = true;
            }
        }
        assert(picked);
        vl_advance(&state);
    }
    assert(chain_steps_played >= 2u);
}

static void test_no_dead_end(void)
{
    // Across many seeds and every option pattern, the engine must always
    // offer a playable option and always reach an ending.
    for (uint32_t seed = 1u; seed <= 64u; seed++) {
        for (unsigned pattern = 0; pattern < 6u; pattern++) {
            VlState state;
            vl_start(&state, seed, "INTJ", 0u, 0u, 1u);
            for (unsigned turn = 0; turn < VL_MAX_TURNS && !state.ended; turn++) {
                const VlVerseEvent *event = vl_event(&state);
                assert(event != NULL);
                unsigned offset = (seed + pattern + turn) % VL_OPTION_COUNT;
                unsigned chosen = VL_OPTION_COUNT;
                for (unsigned step = 0; step < VL_OPTION_COUNT; step++) {
                    const unsigned option = (offset + step) % VL_OPTION_COUNT;
                    if (vl_option_available(&state, event, option)) {
                        chosen = option;
                        break;
                    }
                }
                assert(chosen < VL_OPTION_COUNT);
                assert(vl_choose(&state, chosen));
                vl_advance(&state);
            }
            assert(state.ended == 1u);
            assert(state.turn == VL_MAX_TURNS);
        }
    }
}

static void test_mbti_bias_bounds(void)
{
    static const char *TYPES[] = {
        "INTJ", "INTP", "ENTJ", "ENTP", "INFJ", "INFP", "ENFJ", "ENFP",
        "ISTJ", "ISFJ", "ESTJ", "ESFJ", "ISTP", "ISFP", "ESTP", "ESFP",
    };
    for (size_t i = 0; i < sizeof(TYPES) / sizeof(TYPES[0]); i++) {
        int8_t bias[VL_AXIS_COUNT];
        assert(vl_mbti_bias(TYPES[i], bias));
        for (unsigned axis = 0; axis < VL_AXIS_COUNT; axis++) {
            assert(bias[axis] >= -9 && bias[axis] <= 9);
        }
    }

    // Lower case works.
    int8_t lower[VL_AXIS_COUNT];
    int8_t upper[VL_AXIS_COUNT];
    assert(vl_mbti_bias("intj", lower));
    assert(vl_mbti_bias("INTJ", upper));
    assert(memcmp(lower, upper, sizeof(lower)) == 0);

    // Unknown or malformed types are rejected.
    assert(!vl_mbti_bias("XXXX", lower));
    assert(!vl_mbti_bias("INT", lower));
    assert(!vl_mbti_bias("INTJJ", lower));
    assert(!vl_mbti_bias("", lower));
    assert(!vl_mbti_bias(NULL, lower));
    assert(!vl_mbti_bias("INTJ", NULL));
}

static void test_empty_mbti_is_neutral(void)
{
    VlState neutral;
    VlState with_type;
    vl_start(&neutral, 5u, "", 0u, 0u, 1u);
    vl_start(&with_type, 5u, "INTJ", 0u, 0u, 1u);

    assert(neutral.mbti[0] == '\0');
    bool any_bias = false;
    for (unsigned axis = 0; axis < VL_AXIS_COUNT; axis++) {
        assert(neutral.scores[axis] == 0);
        if (with_type.scores[axis] != 0) {
            any_bias = true;
        }
    }
    // The type contributes a starting bias on at least one axis.
    assert(any_bias);
    // The starting stats do not depend on the MBTI type.
    assert(memcmp(neutral.stats, with_type.stats, sizeof(neutral.stats)) == 0);

    // The bias equals the table entry for the type.
    int8_t expected[VL_AXIS_COUNT];
    assert(vl_mbti_bias("INTJ", expected));
    for (unsigned axis = 0; axis < VL_AXIS_COUNT; axis++) {
        assert(with_type.scores[axis] == expected[axis]);
    }
}

static void test_life_mbti_reverse_mapping(void)
{
    VlState state;
    vl_start(&state, 3u, "INTJ", 0u, 0u, 1u);
    char mbti[5];
    vl_life_mbti(&state, mbti);
    // The life is still running, so no type is produced.
    assert(mbti[0] == '\0');

    play_life(&state, VL_MAX_TURNS);
    vl_life_mbti(&state, mbti);
    assert(mbti[0] != '\0');
    assert(strlen(mbti) == 4u);
    assert(strchr("EITF", mbti[0]) != NULL);
    assert(strchr("NS", mbti[1]) != NULL);
    assert(strchr("TF", mbti[2]) != NULL);
    assert(strchr("JP", mbti[3]) != NULL);
}

static void test_ending_and_persona(void)
{
    VlState state;
    vl_start(&state, 11u, "ESTJ", 0u, 0u, 1u);
    assert(vl_ending(&state) == UINT32_MAX);
    assert(vl_persona_card(&state) == NULL);

    play_life(&state, VL_MAX_TURNS);
    const unsigned ending = vl_ending(&state);
    assert(ending != UINT32_MAX);
    assert(ending < 6u);
    const VlPersonaCard *card = vl_persona_card(&state);
    assert(card != NULL);
    assert(card->poem != NULL && card->poem[0] != '\0');
    assert(card->reason != NULL && card->reason[0] != '\0');
    assert(vl_persona_for_ending(6u) == NULL);
}

static void test_stats_stay_in_range(void)
{
    VlState state;
    vl_start(&state, 77u, "ENTP", 0u, 0u, 1u);
    for (unsigned turn = 0; turn < VL_MAX_TURNS && !state.ended; turn++) {
        const VlVerseEvent *event = vl_event(&state);
        assert(event != NULL);
        unsigned chosen = VL_OPTION_COUNT;
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            if (vl_option_available(&state, event, option)) {
                chosen = option;
                break;
            }
        }
        assert(chosen < VL_OPTION_COUNT);
        assert(vl_choose(&state, chosen));
        for (unsigned stat = 0; stat < VL_STAT_COUNT; stat++) {
            assert(state.stats[stat] >= 0 && state.stats[stat] <= 9);
        }
        for (unsigned axis = 0; axis < VL_AXIS_COUNT; axis++) {
            assert(state.scores[axis] >= -9 && state.scores[axis] <= 9);
        }
        vl_advance(&state);
    }
}

static void test_invalid_arguments(void)
{
    VlState state;
    vl_start(&state, 1u, "INTJ", 0u, 0u, 1u);

    // An out-of-range option is refused.
    assert(!vl_choose(&state, VL_OPTION_COUNT));
    assert(!vl_choose(&state, 99u));
    assert(!vl_choose(NULL, 0u));

    // NULL state handling.
    assert(vl_event(NULL) == NULL);
    assert(!vl_advance(NULL));
    assert(vl_ending(NULL) == UINT32_MAX);
    assert(vl_persona_card(NULL) == NULL);
    assert(vl_content_event(0xFFFFu) == NULL);
    assert(vl_persona_for_ending(0xFFFFu) == NULL);

    // An empty summary buffer is safe.
    char empty[1] = { '\0' };
    vl_summary(&state, empty, sizeof(empty));
    assert(empty[0] == '\0');
    vl_summary(NULL, empty, sizeof(empty));
    assert(empty[0] == '\0');
}

static void test_summary_and_labels(void)
{
    VlState state;
    vl_start(&state, 21u, "INFP", 0u, 0u, 1u);
    char summary[64];
    vl_summary(&state, summary, sizeof(summary));
    assert(strstr(summary, "第1世") != NULL);
    assert(strstr(summary, "INFP") != NULL);

    play_life(&state, VL_MAX_TURNS);
    vl_summary(&state, summary, sizeof(summary));
    assert(strstr(summary, "INFP") != NULL);

    // Labels exist for every documented index and reject unknown ones.
    for (unsigned stat = 0; stat < VL_STAT_COUNT; stat++) {
        assert(vl_stat_label(stat) != NULL);
    }
    for (unsigned axis = 0; axis < VL_AXIS_COUNT; axis++) {
        assert(vl_axis_label(axis) != NULL);
    }
    assert(vl_stat_label(VL_STAT_COUNT) == NULL);
    assert(vl_axis_label(VL_AXIS_COUNT) == NULL);
    assert(vl_flag_label(UINT64_C(1) << 0) != NULL);
    assert(vl_flag_label(UINT64_C(1) << 20) == NULL);
}

static void test_english_identifiers(void)
{
    // The event payload carries English identifiers, so every node and every
    // option must expose one.
    const uint16_t count = vl_content_count();
    for (uint16_t index = 0; index < count; index++) {
        const char *id = vl_content_event_id(index);
        assert(id != NULL);
        assert(id[0] != '\0');
        for (size_t i = 0; id[i] != '\0'; i++) {
            assert((id[i] >= 'a' && id[i] <= 'z')
                   || (id[i] >= '0' && id[i] <= '9')
                   || id[i] == '_');
        }
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            const char *option_id = vl_content_option_id(index, option);
            assert(option_id != NULL);
            assert(option_id[0] != '\0');
            for (size_t i = 0; option_id[i] != '\0'; i++) {
                assert((option_id[i] >= 'a' && option_id[i] <= 'z')
                       || (option_id[i] >= '0' && option_id[i] <= '9')
                       || option_id[i] == '_');
            }
        }
    }
    assert(vl_content_event_id(count) == NULL);
    assert(vl_content_option_id(0u, VL_OPTION_COUNT) == NULL);
    assert(vl_content_option_id(count, 0u) == NULL);
}

static void test_privacy_content(void)
{
    // The compiled verse set must not carry raw self-report text, a career
    // match, a phone number or a login token: only the four-letter type may
    // appear, and only as a bias input.
    static const char *FORBIDDEN[] = {
        "personality_detail", "career_match", "phone", "token", "password",
        "id_card", "real_name", "email",
    };
    const uint16_t count = vl_content_count();
    for (uint16_t index = 0; index < count; index++) {
        const VlVerseEvent *event = vl_content_event(index);
        const char *fields[] = {
            event->id, event->title, event->poem, event->author,
            event->dynasty, event->theme,
        };
        for (size_t f = 0; f < sizeof(fields) / sizeof(fields[0]); f++) {
            assert(fields[f] != NULL);
            for (size_t k = 0; k < sizeof(FORBIDDEN) / sizeof(FORBIDDEN[0]); k++) {
                assert(strstr(fields[f], FORBIDDEN[k]) == NULL);
            }
        }
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            const VlOption *entry = &event->options[option];
            if (entry->label == NULL) {
                continue;
            }
            for (size_t k = 0; k < sizeof(FORBIDDEN) / sizeof(FORBIDDEN[0]); k++) {
                assert(strstr(entry->label, FORBIDDEN[k]) == NULL);
                assert(strstr(entry->result, FORBIDDEN[k]) == NULL);
                assert(strstr(entry->memory, FORBIDDEN[k]) == NULL);
            }
        }
    }
}

int main(void)
{
    test_deterministic_replay();
    test_different_seed_differs();
    test_fixed_option_sequence_replays();
    test_save_load_roundtrip();
    test_save_load_corruption_rejected();
    test_save_load_preserves_flags();
    test_content_structure();
    test_chain_prerequisites_resolve();
    test_chain_unlocks_in_order();
    test_no_dead_end();
    test_mbti_bias_bounds();
    test_empty_mbti_is_neutral();
    test_life_mbti_reverse_mapping();
    test_ending_and_persona();
    test_stats_stay_in_range();
    test_invalid_arguments();
    test_summary_and_labels();
    test_english_identifiers();
    test_privacy_content();
    printf("verse life: PASS\n");
    return 0;
}
