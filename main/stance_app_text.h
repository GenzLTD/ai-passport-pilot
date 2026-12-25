// main/stance_app_text.h
// Stance Compass screen text rendering.
//
// Pure C99, no ESP-IDF / LVGL dependency, so every page layout is host
// testable (AGENTS.md: keep layout calculations independent from LVGL).
//
// All copy is ASCII: the default Montserrat font has no Chinese glyphs.
//
// Privacy: the pages show a bounded option ID and a 4-byte short ID only.
// No free text, names, avatars, phone numbers or talent profiles.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "stance.h"

#ifdef __cplusplus
extern "C" {
#endif

// TODAY page: the daily question with its three options and the cursor.
size_t stance_text_today(char *out, size_t cap, const stance_question_t *question,
                          stance_choice_t cursor, bool time_unsynced);

// MY STANCE page: the picked stance, or a prompt to pick one.
size_t stance_text_my_stance(char *out, size_t cap, const stance_question_t *question,
                              stance_choice_t choice, bool picking);

// COMPASS page: my stance against the peer's, the relation and the topic.
size_t stance_text_compass(char *out, size_t cap, const stance_question_t *question,
                            stance_choice_t self_choice, stance_choice_t peer_choice,
                            stance_relation_t relation, const char *peer_label);

// ENCOUNTERS page: today's local log.
size_t stance_text_encounters(char *out, size_t cap, const stance_state_t *state,
                               const stance_question_t *question);

#ifdef __cplusplus
}
#endif
