// main/identity_card_text.h
// Layer-0 public-self card text renderer.
//
// Pure C99, no ESP-IDF / LVGL dependency, so the layout can be verified on the
// host. The card must always reflect the live value/interest bitmasks: a
// hardcoded tag list would show stale labels after the owner edits tags.
//
// Tag names come from components/consensus (the single tag taxonomy).
#pragma once

#include <stddef.h>
#include <stdint.h>

// Number of tag names rendered per line. Kept small so the longest possible
// line still fits the 196 px card panel without wrapping.
#define IDENTITY_CARD_VALUE_SLOTS   3u
#define IDENTITY_CARD_INTEREST_SLOTS 3u

// Render the Layer-0 public-self card body into `out`.
//
// `value_mask` and `interest_mask` are the live masks from
// consensus_profile_t. Tags are listed in ascending tag-id order; when more
// tags are set than fit on a line, the remainder is reported as "+N".
// A section with no tags set renders "-".
//
// Returns the number of bytes written excluding the terminating NUL, or 0 on
// invalid arguments or when the buffer is too small (in which case `out` is
// left empty).
size_t identity_card_text_render(char *out, size_t cap,
                                 const char *short_id,
                                 uint32_t value_mask,
                                 uint32_t interest_mask);
