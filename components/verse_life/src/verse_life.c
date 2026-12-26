// components/verse_life/src/verse_life.c
#include "verse_life.h"

#include <stdio.h>
#include <string.h>

#define VL_SAVE_MAGIC   0x56530001u
#define VL_SAVE_VERSION 1u

// --- deterministic RNG -----------------------------------------------------
// xorshift32: the same seed and the same choice sequence always replay the
// same life.
static uint32_t rng_next(VlState *s)
{
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x == 0u ? 0x9E3779B9u : x;
    return s->rng;
}

static uint32_t crc32(uint32_t state, const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    for (size_t i = 0; i < size; i++) {
        state ^= bytes[i];
        for (unsigned bit = 0; bit < 8u; bit++) {
            state = (state >> 1) ^ ((0u - (state & 1u)) & 0xEDB88320u);
        }
    }
    return state;
}

// --- explicit little-endian codec -----------------------------------------
// The save format is written field by field instead of by memcpy-ing the
// struct, because the host compiler and the Xtensa compiler may disagree on
// struct padding. A byte-explicit format keeps a save portable between the
// host test and the device.
static void put_u8(uint8_t *p, uint8_t v) { p[0] = v; }

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void put_u64(uint8_t *p, uint64_t v)
{
    put_u32(p, (uint32_t)(v & 0xFFFFFFFFu));
    put_u32(p + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFu));
}

static void put_i16(uint8_t *p, int16_t v) { put_u16(p, (uint16_t)v); }

static uint8_t get_u8(const uint8_t *p) { return p[0]; }

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get_u64(const uint8_t *p)
{
    return (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
}

static int16_t get_i16(const uint8_t *p) { return (int16_t)get_u16(p); }

// --- node bookkeeping ------------------------------------------------------
// seen[0] and seen[1] hold the bitmap of verse nodes already played (128
// nodes). seen[2] packs four bits per chain id, holding the highest chain
// step completed for that chain (0 = nothing completed).
static bool node_played(const VlState *s, uint16_t index)
{
    if (index < 64u) {
        return (s->seen[0] & (UINT64_C(1) << index)) != 0u;
    }
    if (index < 128u) {
        return (s->seen[1] & (UINT64_C(1) << (index - 64u))) != 0u;
    }
    return false;
}

static void node_mark_played(VlState *s, uint16_t index)
{
    if (index < 64u) {
        s->seen[0] |= (UINT64_C(1) << index);
    } else if (index < 128u) {
        s->seen[1] |= (UINT64_C(1) << (index - 64u));
    }
}

static unsigned chain_progress(const VlState *s, int8_t chain)
{
    if (chain < 0 || chain > 15) {
        return 0u;
    }
    return (unsigned)((s->seen[2] >> ((unsigned)chain * 4u)) & 0xFu);
}

static void chain_mark_step(VlState *s, int8_t chain, uint8_t step)
{
    if (chain < 0 || chain > 15) {
        return;
    }
    const unsigned shift = (unsigned)chain * 4u;
    const unsigned mask = 0xFu << shift;
    const unsigned progress = chain_progress(s, chain);
    if (step > progress) {
        s->seen[2] = (s->seen[2] & ~mask) | ((uint64_t)step << shift);
    }
}

// --- node selection --------------------------------------------------------
// Pick the next verse node. The rule set, in order:
//
// 1. A chain whose previous step was just completed continues into its next
//    step, so a chain reads as one continuous arc.
// 2. Otherwise a node that has not been played yet and whose prerequisites
//    hold is drawn from the deterministic RNG.
// 3. When every eligible node was already played, the pool falls back to the
//    nodes that are merely available, so a life never dead-ends.
//
// The age window keeps an eight-year-old out of verses about parting and a
// ninety-year-old out of verses about school; the flag prerequisites keep the
// chain arc gated on what the player actually did.
static uint16_t pick_next_node(VlState *s)
{
    const uint16_t count = vl_content_count();
    if (count == 0u) {
        return 0u;
    }

    // 1. Chain continuation.
    const VlVerseEvent *current = vl_content_event(s->current);
    if (current != NULL && current->chain >= 0) {
        const unsigned progress = chain_progress(s, current->chain);
        for (uint16_t i = 0; i < count; i++) {
            const VlVerseEvent *candidate = vl_content_event(i);
            if (candidate->chain != current->chain) {
                continue;
            }
            if (candidate->step != progress + 1u) {
                continue;
            }
            if (!vl_event_available(s, candidate)) {
                continue;
            }
            return i;
        }
    }

    // 2. Unplayed nodes whose prerequisites hold.
    uint16_t eligible_count = 0u;
    for (uint16_t i = 0; i < count; i++) {
        const VlVerseEvent *candidate = vl_content_event(i);
        if (node_played(s, i) || !vl_event_available(s, candidate)) {
            continue;
        }
        eligible_count++;
    }
    if (eligible_count > 0u) {
        uint32_t draw = rng_next(s) % eligible_count;
        for (uint16_t i = 0; i < count; i++) {
            const VlVerseEvent *candidate = vl_content_event(i);
            if (node_played(s, i) || !vl_event_available(s, candidate)) {
                continue;
            }
            if (draw == 0u) {
                return i;
            }
            draw--;
        }
    }

    // 3. Fall back to any available node, so a life never dead-ends once the
    //    unplayed pool is exhausted.
    uint16_t fallback_count = 0u;
    for (uint16_t i = 0; i < count; i++) {
        if (vl_event_available(s, vl_content_event(i))) {
            fallback_count++;
        }
    }
    if (fallback_count > 0u) {
        uint32_t draw = rng_next(s) % fallback_count;
        for (uint16_t i = 0; i < count; i++) {
            if (!vl_event_available(s, vl_content_event(i))) {
                continue;
            }
            if (draw == 0u) {
                return i;
            }
            draw--;
        }
    }

    // 4. Nothing is available at all; keep the current node so the life can
    // still advance to its ending.
    return s->current;
}

// --- lifecycle -------------------------------------------------------------
void vl_new(VlState *s, uint32_t seed, const char *mbti)
{
    vl_start(s, seed, mbti, 0u, 0u, 0u);
}

void vl_start(VlState *s, uint32_t seed, const char *mbti,
              uint8_t dynasty, uint8_t family, uint8_t talent)
{
    if (s == NULL) {
        return;
    }
    memset(s, 0, sizeof(*s));
    s->seed = seed == 0u ? 1u : seed;
    s->rng = s->seed;
    s->age = 8u;
    s->turn = 0u;
    s->ended = 0u;
    s->talent = talent == 0u ? 1u : talent;
    s->dynasty = dynasty;
    s->family = family;

    // Neutral starting stats; the MBTI bias shifts the axes only.
    for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
        s->stats[i] = 3;
    }
    for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
        s->scores[i] = 0;
    }

    if (mbti != NULL && mbti[0] != '\0') {
        int8_t bias[VL_AXIS_COUNT];
        if (vl_mbti_bias(mbti, bias)) {
            for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
                s->scores[i] = bias[i];
            }
            size_t len = strlen(mbti);
            if (len >= VL_MBTI_LEN) {
                len = VL_MBTI_LEN - 1u;
            }
            memcpy(s->mbti, mbti, len);
            s->mbti[len] = '\0';
        }
    }

    s->current = pick_next_node(s);
}

const VlVerseEvent *vl_event(const VlState *s)
{
    if (s == NULL || s->ended) {
        return NULL;
    }
    return vl_content_event(s->current);
}

bool vl_event_available(const VlState *s, const VlVerseEvent *event)
{
    if (s == NULL || event == NULL) {
        return false;
    }
    // Age window.
    if (event->min_age > 0u && s->age < event->min_age) {
        return false;
    }
    if (event->max_age > 0u && s->age > event->max_age) {
        return false;
    }
    // Required flags must all be carried.
    if ((s->flags & event->requires) != event->requires) {
        return false;
    }
    // Excluded flags block the node.
    if ((s->flags & event->excludes) != 0u) {
        return false;
    }
    // Chain nodes unlock in order and never replay a finished step.
    if (event->chain >= 0) {
        const unsigned progress = chain_progress(s, event->chain);
        if (progress >= (unsigned)event->step) {
            return false;
        }
        if (event->step > 1u && progress < (unsigned)event->step - 1u) {
            return false;
        }
    }
    return true;
}

bool vl_option_available(const VlState *s, const VlVerseEvent *event,
                         unsigned option)
{
    if (s == NULL || event == NULL || option >= VL_OPTION_COUNT) {
        return false;
    }
    if (s->ended) {
        return false;
    }
    const VlOption *opt = &event->options[option];
    if (opt->min_stat < 0) {
        return true;
    }
    const unsigned stat = (unsigned)opt->min_stat;
    if (stat >= VL_STAT_COUNT) {
        return false;
    }
    return s->stats[stat] >= (int16_t)opt->min_value;
}

bool vl_choose(VlState *s, unsigned option)
{
    if (s == NULL || s->ended || option >= VL_OPTION_COUNT) {
        return false;
    }
    const VlVerseEvent *event = vl_content_event(s->current);
    if (event == NULL || !vl_option_available(s, event, option)) {
        return false;
    }
    const VlOption *opt = &event->options[option];

    for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
        int16_t next = (int16_t)(s->stats[i] + opt->delta[i]);
        if (next < 0) next = 0;
        if (next > 9) next = 9;
        s->stats[i] = next;
    }
    for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
        int16_t next = (int16_t)(s->scores[i] + opt->scores[i]);
        if (next < -9) next = -9;
        if (next > 9) next = 9;
        s->scores[i] = next;
    }
    s->flags |= opt->set;

    if (s->turn < VL_MAX_TURNS) {
        VlRecord *record = &s->history[s->turn];
        record->event_id = s->current;
        record->option = (uint8_t)option;
        for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
            record->stats[i] = (int8_t)s->stats[i];
        }
        for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
            record->scores[i] = (int8_t)s->scores[i];
        }
    }

    node_mark_played(s, s->current);
    if (event->chain >= 0) {
        chain_mark_step(s, event->chain, event->step);
    }
    return true;
}

bool vl_advance(VlState *s)
{
    if (s == NULL || s->ended) {
        return false;
    }
    s->turn++;
    s->age += 2u;

    if (s->turn >= VL_MAX_TURNS) {
        s->ended = 1u;
        return true;
    }

    s->current = pick_next_node(s);
    return false;
}

unsigned vl_ending(const VlState *s)
{
    if (s == NULL || !s->ended) {
        return UINT32_MAX;
    }
    // The dominant axis picks the persona; a flat profile falls back to the
    // balanced card.
    int best = 0;
    int best_value = 0;
    int distinct = 0;
    for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
        const int value = s->scores[i] < 0 ? -s->scores[i] : s->scores[i];
        if (value > 0) {
            distinct++;
        }
        if (s->scores[i] > best_value) {
            best_value = s->scores[i];
            best = (int)i;
        }
    }
    if (best_value <= 0 || distinct <= 1) {
        return 5u;  // the balanced card
    }
    return (unsigned)best;
}

const VlPersonaCard *vl_persona_card(const VlState *s)
{
    const unsigned ending = vl_ending(s);
    if (ending == UINT32_MAX) {
        return NULL;
    }
    return vl_persona_for_ending(ending);
}

void vl_life_mbti(const VlState *s, char out[5])
{
    if (out == NULL) {
        return;
    }
    out[0] = '\0';
    if (s == NULL || !s->ended) {
        return;
    }
    // A playful mirror of the six axes, not a clinical result.
    const int i = s->scores[VL_AXIS_SCHOLAR];
    const int a = s->scores[VL_AXIS_ARTISAN];
    const int t = s->scores[VL_AXIS_TRADER];
    const int k = s->scores[VL_AXIS_KIND];
    const int h = s->scores[VL_AXIS_HUMOR];
    const int e = s->scores[VL_AXIS_EXPLORER];

    out[0] = ((h + e) > (i + k)) ? 'E' : 'I';
    out[1] = ((e + i) > (t + a)) ? 'N' : 'S';
    out[2] = ((t + i) > (k + h)) ? 'T' : 'F';
    out[3] = ((a + t) > (e + h)) ? 'J' : 'P';
    out[4] = '\0';
}

void vl_summary(const VlState *s, char *out, size_t size)
{
    if (out == NULL || size == 0u) {
        return;
    }
    out[0] = '\0';
    if (s == NULL) {
        return;
    }
    const unsigned ending = vl_ending(s);
    const VlPersonaCard *card = ending == UINT32_MAX ? NULL
                                                   : vl_persona_for_ending(ending);
    snprintf(out, size, "第%u世 %s%s", (unsigned)s->turn + 1u,
             s->mbti[0] != '\0' ? s->mbti : "    ",
             card != NULL ? card->poem : "...");
}

// --- persistence -----------------------------------------------------------
// Byte-explicit layout:
//   0  magic u32 | 4 version u32 | 8 seed u32 | 12 rng u32
//   16 flags u64 | 24 seen[0] u64 | 32 seen[1] u64 | 40 seen[2] u64
//   48 current u16 | 50 turn u8 | 51 ended u8 | 52 age u8
//   53 dynasty u8 | 54 family u8 | 55 talent u8
//   56 stats[4] i16 | 64 scores[6] i16 | 76 mbti[5]
//   81 history[VL_MAX_TURNS] (13 bytes each) | 289 crc u32
#define VL_SAVE_CRC_OFFSET 289u
#define VL_SAVE_BYTES_USED (VL_SAVE_CRC_OFFSET + 4u)
#define VL_RECORD_BYTES    13u

bool vl_save(const VlState *s, uint8_t out[VL_SAVE_BYTES])
{
    if (s == NULL || out == NULL) {
        return false;
    }
    memset(out, 0, VL_SAVE_BYTES);

    put_u32(out + 0, VL_SAVE_MAGIC);
    put_u32(out + 4, VL_SAVE_VERSION);
    put_u32(out + 8, s->seed);
    put_u32(out + 12, s->rng);
    put_u64(out + 16, s->flags);
    put_u64(out + 24, s->seen[0]);
    put_u64(out + 32, s->seen[1]);
    put_u64(out + 40, s->seen[2]);
    put_u16(out + 48, s->current);
    put_u8(out + 50, s->turn);
    put_u8(out + 51, s->ended);
    put_u8(out + 52, s->age);
    put_u8(out + 53, s->dynasty);
    put_u8(out + 54, s->family);
    put_u8(out + 55, s->talent);
    for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
        put_i16(out + 56u + i * 2u, s->stats[i]);
    }
    for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
        put_i16(out + 64u + i * 2u, s->scores[i]);
    }
    memcpy(out + 76u, s->mbti, sizeof(s->mbti));

    uint8_t *cursor = out + 81u;
    for (unsigned t = 0; t < VL_MAX_TURNS; t++) {
        const VlRecord *record = &s->history[t];
        put_u16(cursor, record->event_id);
        put_u8(cursor + 2u, record->option);
        for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
            put_u8(cursor + 3u + i, (uint8_t)record->stats[i]);
        }
        for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
            put_u8(cursor + 7u + i, (uint8_t)record->scores[i]);
        }
        cursor += VL_RECORD_BYTES;
    }

    const uint32_t crc = crc32(UINT32_MAX, out, VL_SAVE_CRC_OFFSET) ^ UINT32_MAX;
    put_u32(out + VL_SAVE_CRC_OFFSET, crc);
    return true;
}

bool vl_load(VlState *s, const uint8_t *data, size_t size)
{
    if (s == NULL || data == NULL || size < VL_SAVE_BYTES) {
        return false;
    }
    if (get_u32(data + 0) != VL_SAVE_MAGIC
        || get_u32(data + 4) != VL_SAVE_VERSION) {
        return false;
    }
    const uint32_t expected = get_u32(data + VL_SAVE_CRC_OFFSET);
    const uint32_t actual = crc32(UINT32_MAX, data, VL_SAVE_CRC_OFFSET) ^ UINT32_MAX;
    if (expected != actual) {
        return false;
    }

    memset(s, 0, sizeof(*s));
    s->seed = get_u32(data + 8);
    s->rng = get_u32(data + 12);
    s->flags = get_u64(data + 16);
    s->seen[0] = get_u64(data + 24);
    s->seen[1] = get_u64(data + 32);
    s->seen[2] = get_u64(data + 40);
    s->current = get_u16(data + 48);
    s->turn = get_u8(data + 50);
    s->ended = get_u8(data + 51);
    s->age = get_u8(data + 52);
    s->dynasty = get_u8(data + 53);
    s->family = get_u8(data + 54);
    s->talent = get_u8(data + 55);
    for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
        s->stats[i] = get_i16(data + 56u + i * 2u);
    }
    for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
        s->scores[i] = get_i16(data + 64u + i * 2u);
    }
    memcpy(s->mbti, data + 76u, sizeof(s->mbti));

    const uint8_t *cursor = data + 81u;
    for (unsigned t = 0; t < VL_MAX_TURNS; t++) {
        VlRecord *record = &s->history[t];
        record->event_id = get_u16(cursor);
        record->option = get_u8(cursor + 2u);
        for (unsigned i = 0; i < VL_STAT_COUNT; i++) {
            record->stats[i] = (int8_t)get_u8(cursor + 3u + i);
        }
        for (unsigned i = 0; i < VL_AXIS_COUNT; i++) {
            record->scores[i] = (int8_t)get_u8(cursor + 7u + i);
        }
        cursor += VL_RECORD_BYTES;
    }
    return true;
}
