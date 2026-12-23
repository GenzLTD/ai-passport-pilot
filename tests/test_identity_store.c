#include "identity_store.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    identity_store_record_t slots[2];
    bool present[2];
    bool fail_write;
    int writes;
} mock_store_t;

static identity_store_io_result_t mock_read(
    identity_store_slot_t slot,
    identity_store_record_t *record,
    void *user)
{
    mock_store_t *store = (mock_store_t *)user;
    if (!store->present[slot]) {
        return IDENTITY_STORE_IO_NOT_FOUND;
    }
    *record = store->slots[slot];
    return IDENTITY_STORE_IO_OK;
}

static identity_store_io_result_t mock_write(
    identity_store_slot_t slot,
    const identity_store_record_t *record,
    void *user)
{
    mock_store_t *store = (mock_store_t *)user;
    store->writes++;
    if (store->fail_write) {
        return IDENTITY_STORE_IO_ERROR;
    }
    store->slots[slot] = *record;
    store->present[slot] = true;
    return IDENTITY_STORE_IO_OK;
}

static identity_store_io_t mock_io(mock_store_t *store)
{
    identity_store_io_t io = {
        .read = mock_read,
        .write = mock_write,
        .user = store,
    };
    return io;
}

static void test_record_validation(void)
{
    mock_store_t store = {0};
    identity_store_io_t io = mock_io(&store);
    identity_store_record_t record;
    assert(identity_store_save(&io, "defc", 0x1234u, 0x5678u, &record)
           == IDENTITY_STORE_OK);
    assert(identity_store_record_valid(&record));
    assert(record.sequence == 1u);
    assert(!identity_store_short_id_valid("abc"));
    assert(!identity_store_short_id_valid("bad-id"));
    assert(identity_store_short_id_valid("defc"));
    record.crc ^= 1u;
    assert(!identity_store_record_valid(&record));
}

static void test_dual_slots_and_load(void)
{
    mock_store_t store = {0};
    identity_store_io_t io = mock_io(&store);
    identity_store_record_t record;
    assert(identity_store_save(&io, "defc", 1u, 2u, &record)
           == IDENTITY_STORE_OK);
    assert(record.sequence == 1u);
    assert(store.present[IDENTITY_STORE_SLOT_A]);
    assert(!store.present[IDENTITY_STORE_SLOT_B]);

    assert(identity_store_save(&io, "defc", 3u, 4u, &record)
           == IDENTITY_STORE_OK);
    assert(record.sequence == 2u);
    assert(store.present[IDENTITY_STORE_SLOT_B]);

    identity_store_record_t loaded;
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(loaded.sequence == 2u);
    assert(loaded.value_mask == 3u);
    assert(loaded.interest_mask == 4u);

    store.slots[IDENTITY_STORE_SLOT_A].crc ^= 1u;
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(loaded.sequence == 2u);
}

static void test_write_failure_preserves_old_slot(void)
{
    mock_store_t store = {0};
    identity_store_io_t io = mock_io(&store);
    identity_store_record_t record;
    assert(identity_store_save(&io, "defc", 1u, 2u, &record)
           == IDENTITY_STORE_OK);
    const identity_store_record_t old = store.slots[IDENTITY_STORE_SLOT_A];

    store.fail_write = true;
    assert(identity_store_save(&io, "defc", 3u, 4u, &record)
           == IDENTITY_STORE_ERROR);
    assert(store.slots[IDENTITY_STORE_SLOT_A].sequence == old.sequence);
    assert(store.slots[IDENTITY_STORE_SLOT_A].value_mask == old.value_mask);
    assert(!store.present[IDENTITY_STORE_SLOT_B]);
}

static void test_sequence_wrap_and_invalid_input(void)
{
    assert(identity_store_sequence_newer(1u, UINT32_MAX));
    assert(!identity_store_sequence_newer(UINT32_MAX, 1u));

    mock_store_t store = {0};
    identity_store_io_t io = mock_io(&store);
    identity_store_record_t record;
    assert(identity_store_save(&io, "bad-id", 1u, 2u, &record)
           == IDENTITY_STORE_INVALID_ARGUMENT);
    assert(store.writes == 0);
}

static void test_equal_sequence_uses_b_then_writes_a(void)
{
    mock_store_t store = {0};
    identity_store_io_t io = mock_io(&store);
    identity_store_record_t record;
    assert(identity_store_save(&io, "defc", 1u, 2u, &record)
           == IDENTITY_STORE_OK);
    assert(store.present[IDENTITY_STORE_SLOT_A]);

    store.slots[IDENTITY_STORE_SLOT_B] = store.slots[IDENTITY_STORE_SLOT_A];
    store.present[IDENTITY_STORE_SLOT_B] = true;
    assert(identity_store_save(&io, "defc", 3u, 4u, &record)
           == IDENTITY_STORE_OK);
    assert(record.sequence == 2u);
    assert(store.slots[IDENTITY_STORE_SLOT_A].sequence == 2u);
    assert(store.slots[IDENTITY_STORE_SLOT_B].sequence == 1u);
}

int main(void)
{
    test_record_validation();
    test_dual_slots_and_load();
    test_write_failure_preserves_old_slot();
    test_sequence_wrap_and_invalid_input();
    test_equal_sequence_uses_b_then_writes_a();
    puts("Identity persistence: PASS");
    return 0;
}
