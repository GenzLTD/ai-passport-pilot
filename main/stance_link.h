// main/stance_link.h
// Stance Compass tap channel.
//
// One abstraction, three backends (review spec section 4):
//   P1 mock  — local mock peers, the current implementation;
//   P2 BLE   — device-link-v1 GATT, reusing components/device_link;
//   P3 NFC   — NTAG213 NDEF frames.
//
// The page logic only ever sees stance_wire_frame_t, so swapping a backend
// never touches the UI or components/stance.
#pragma once

#include "esp_err.h"
#include "stance.h"

#ifdef __cplusplus
extern "C" {
#endif

// Start one tap. On success `out_peer` holds the peer's stance frame and
// `out_label` the peer's short label (at least 4 characters).
//
// Mock peers are cycled in order; the call is non-blocking and must not be
// called from a button callback.
esp_err_t stance_link_request(uint8_t out_peer[STANCE_WIRE_SIZE],
                               char *out_label, size_t label_cap);

// Number of mock peers available.
uint8_t stance_link_peer_count(void);

#ifdef __cplusplus
}
#endif
