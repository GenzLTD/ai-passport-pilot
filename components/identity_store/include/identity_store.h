#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IDENTITY_STORE_MAGIC 0xA1D17A01u
#define IDENTITY_STORE_VERSION 1u
#define IDENTITY_STORE_SHORT_ID_MAX 32u

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;
    char short_id[IDENTITY_STORE_SHORT_ID_MAX + 1u];
    uint32_t value_mask;
    uint32_t interest_mask;
    uint32_t crc;
} identity_store_record_t;

typedef enum {
    IDENTITY_STORE_SLOT_A = 0,
    IDENTITY_STORE_SLOT_B = 1,
} identity_store_slot_t;

typedef enum {
    IDENTITY_STORE_IO_OK = 0,
    IDENTITY_STORE_IO_NOT_FOUND,
    IDENTITY_STORE_IO_INVALID,
    IDENTITY_STORE_IO_ERROR,
} identity_store_io_result_t;

typedef identity_store_io_result_t (*identity_store_read_cb_t)(
    identity_store_slot_t slot,
    identity_store_record_t *record,
    void *user);

typedef identity_store_io_result_t (*identity_store_write_cb_t)(
    identity_store_slot_t slot,
    const identity_store_record_t *record,
    void *user);

typedef struct {
    identity_store_read_cb_t read;
    identity_store_write_cb_t write;
    void *user;
} identity_store_io_t;

typedef enum {
    IDENTITY_STORE_OK = 0,
    IDENTITY_STORE_NOT_FOUND,
    IDENTITY_STORE_ERROR,
    IDENTITY_STORE_INVALID_ARGUMENT,
} identity_store_result_t;

bool identity_store_short_id_valid(const char *short_id);
bool identity_store_record_valid(const identity_store_record_t *record);
bool identity_store_sequence_newer(uint32_t a, uint32_t b);

identity_store_result_t identity_store_load(
    const identity_store_io_t *io,
    identity_store_record_t *out);

identity_store_result_t identity_store_save(
    const identity_store_io_t *io,
    const char *short_id,
    uint32_t value_mask,
    uint32_t interest_mask,
    identity_store_record_t *out);

#ifdef __cplusplus
}
#endif
