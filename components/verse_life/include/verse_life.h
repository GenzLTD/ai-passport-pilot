// components/verse_life/include/verse_life.h
// Verse Life — MBTI x poetry main scene engine.
//
// Pure C99, no ESP-IDF / LVGL dependency: every rule is host-testable.
//
// The engine is data-driven, mirroring the proven kernel of the
// ai-passport-ancient-life project: a node table, three options per node,
// each option carrying stat deltas and six-axis tendency scores, with
// bitflag prerequisites. Nothing here is copied source; only the shape of
// the data model is referenced.
//
// Privacy: the MBTI type is a four-letter code used as a starting bias and
// mapped back into the closing persona card. Raw self-reports, the full
// personality detail and any career match never reach the device.
//
// The offline curated verse set is compiled into the firmware, so the play
// works with no network. A later Settings action may refresh the set from the
// cloud; that path is not implemented here.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VL_MAX_TURNS      16u
#define VL_SAVE_BYTES     512u
#define VL_SCROLL_MAX     12u
#define VL_SCROLL_BYTES   2432u
#define VL_STAT_COUNT      4u
#define VL_AXIS_COUNT      6u
#define VL_OPTION_COUNT    3u
#define VL_MBTI_LEN        5u
#define VL_CHAIN_COUNT     12u
// The verse table is compiled in, so its size is bounded at build time. The
// played-node bitmap in VlState covers this many nodes.
#define VL_CONTENT_MAX     64u

// The four stats, in the order used by every delta array.
enum {
    VL_STAT_HEALTH = 0,
    VL_STAT_MONEY = 1,
    VL_STAT_LEARNING = 2,
    VL_STAT_RELATIONS = 3,
};

// The six tendency axes, in the order used by every score array.
enum {
    VL_AXIS_SCHOLAR = 0,
    VL_AXIS_ARTISAN = 1,
    VL_AXIS_TRADER = 2,
    VL_AXIS_KIND = 3,
    VL_AXIS_HUMOR = 4,
    VL_AXIS_EXPLORER = 5,
};

// Flag bits granted by options and required by verse nodes.
enum {
    VL_FLAG_STUDY  = 0x0001u,
    VL_FLAG_TRAVEL = 0x0002u,
    VL_FLAG_WEALTH = 0x0004u,
    VL_FLAG_FRIEND = 0x0008u,
    VL_FLAG_CRAFT  = 0x0010u,
    VL_FLAG_CALM   = 0x0020u,
};

typedef struct {
    const char *label;
    const char *result;
    const char *memory;
    const char *label_id;   // English identifier, used in event payloads
    int8_t  delta[VL_STAT_COUNT];
    int8_t  scores[VL_AXIS_COUNT];
    uint64_t set;        // bitflags granted by this option
    int8_t  min_stat;    // required stat value, or a negative value for "no gate"
    uint8_t min_value;   // required value of the gated stat
    uint8_t risk;        // 0 = safe, 1 = risky
} VlOption;

typedef struct {
    const char *id;
    const char *title;
    const char *poem;
    const char *author;
    const char *dynasty;
    const char *theme;
    uint8_t  min_age;
    uint8_t  max_age;
    uint8_t  scene;
    int8_t   chain;      // -1 = ordinary node, 0..11 = chain id
    uint8_t  step;       // step within a chain
    uint64_t requires;   // bitflags the state must carry
    uint64_t excludes;   // bitflags that block this node
    VlOption options[VL_OPTION_COUNT];
} VlVerseEvent;

typedef struct {
    const char *poem;
    const char *author;
    const char *dynasty;
    int8_t  weights[VL_AXIS_COUNT];
    const char *reason;
} VlPersonaCard;

typedef struct {
    uint16_t event_id;   // node the turn was played on
    uint8_t  option;     // chosen option index
    int8_t   stats[VL_STAT_COUNT];   // stats after the choice
    int8_t   scores[VL_AXIS_COUNT];  // axes after the choice
} VlRecord;

typedef struct {
    uint32_t rng;
    uint32_t seed;
    uint64_t flags;
    // seen[0]: bitmap of verse nodes already played in this life.
    // seen[1]: bitmap of chain steps already completed.
    // seen[2]: reserved for future use.
    uint64_t seen[3];
    uint16_t current;
    int16_t  stats[VL_STAT_COUNT];
    int16_t  scores[VL_AXIS_COUNT];
    uint8_t  dynasty;
    uint8_t  family;
    uint8_t  age;
    uint8_t  turn;
    uint8_t  ended;
    uint8_t  talent;
    char     mbti[VL_MBTI_LEN];   // empty when unset
    VlRecord history[VL_MAX_TURNS];
} VlState;

// --- lifecycle -------------------------------------------------------------

// Start a new life with the neutral defaults (no dynasty, family or talent
// chosen). `seed` drives the deterministic RNG; `mbti` is an optional
// four-letter type used as the starting bias (NULL or "" for the neutral
// default).
void vl_new(VlState *s, uint32_t seed, const char *mbti);

// Start a new life after the prologue choices. `dynasty`, `family` and
// `talent` are the indexes the player picked.
void vl_start(VlState *s, uint32_t seed, const char *mbti,
              uint8_t dynasty, uint8_t family, uint8_t talent);

// The node for the current turn, or NULL when the life has ended.
const VlVerseEvent *vl_event(const VlState *s);

// True when the node may be played in the current state: the age window, the
// required flags, the excluded flags and the chain prerequisites all hold.
bool vl_event_available(const VlState *s, const VlVerseEvent *event);

// True when the option may be picked: the stat gate (min_stat / min_value)
// holds and the life is still running.
bool vl_option_available(const VlState *s, const VlVerseEvent *event,
                         unsigned option);

// Apply a choice to the current node. Returns false when the life has ended,
// the option index is out of range or the option is gated shut.
bool vl_choose(VlState *s, unsigned option);

// Move to the next turn. Returns false when the life is already over.
bool vl_advance(VlState *s);

// The ending index for the finished life, or UINT32_MAX while it is running.
unsigned vl_ending(const VlState *s);

// The persona card for the finished life, or NULL while it is running.
const VlPersonaCard *vl_persona_card(const VlState *s);

// The four-letter "life MBTI" read back from the six-axis profile, written
// into `out` (5 bytes). This is the reverse direction of the input bias and
// is a playful mirror, not a clinical result. `out` is left empty while the
// life is still running.
void vl_life_mbti(const VlState *s, char out[5]);

// A one-line summary of the current life, for the scroll page.
void vl_summary(const VlState *s, char *out, size_t size);

// --- persistence -----------------------------------------------------------

// Serialize the state into `out` (VL_SAVE_BYTES bytes). Returns false when
// the state is invalid.
bool vl_save(const VlState *s, uint8_t out[VL_SAVE_BYTES]);

// Restore a state. Returns false on a bad magic, a bad version or a CRC
// mismatch.
bool vl_load(VlState *s, const uint8_t *data, size_t size);

// --- content ---------------------------------------------------------------

// The compiled offline verse set.
const VlVerseEvent *vl_content_event(uint16_t index);
uint16_t vl_content_count(void);

// The persona card for an ending index, or NULL when out of range.
const VlPersonaCard *vl_persona_for_ending(unsigned ending);

// The MBTI starting bias for a four-letter type. Returns false when the type
// is not one of the sixteen.
bool vl_mbti_bias(const char *mbti, int8_t bias[VL_AXIS_COUNT]);

// A short Chinese label for one flag bit, or NULL when the bit is unknown.
const char *vl_flag_label(uint64_t flag);

// The English identifier of a verse node, used in event payloads so the
// contract stays free of non-ASCII prose. Returns NULL when the index is out
// of range.
const char *vl_content_event_id(uint16_t index);

// The English label of one option of a verse node, used in event payloads.
// Returns NULL when the index or the option is out of range.
const char *vl_content_option_id(uint16_t index, unsigned option);

// A short Chinese label for one stat index, or NULL when the index is
// unknown.
const char *vl_stat_label(unsigned stat);

// A short Chinese label for one axis index, or NULL when the index is
// unknown.
const char *vl_axis_label(unsigned axis);

#ifdef __cplusplus
}
#endif
