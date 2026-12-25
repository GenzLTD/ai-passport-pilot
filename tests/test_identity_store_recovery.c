// Host-only recovery tests for A1 identity persistence (issue #7).
// Links the real pure-C identity_store and consensus components, so the
// alternating A/B slot state machine is exercised without ESP-IDF or LVGL.
// These tests complement (not replace) tests/test_identity_store.c and do not
// claim on-device display or NVS flash validation.
#include "identity_store.h"
#include "consensus.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef enum {
    FAULT_NONE = 0,
    FAULT_PARTIAL_WRITE,   // power loss mid-write: target slot ends up torn
    FAULT_COMMIT_FAIL,     // nvs_commit() fails: target slot untouched
} fault_t;

typedef struct {
    identity_store_record_t slots[2];
    bool present[2];
    fault_t fault;
    int writes;
    int injected;
    unsigned rng;
} nvs_mock_t;

static unsigned next_rand(nvs_mock_t *m) {
    m->rng = m->rng * 1103515245u + 12345u;
    return (m->rng >> 16) & 0x7FFFu;
}

static identity_store_io_result_t mock_read(
    identity_store_slot_t slot, identity_store_record_t *record, void *user) {
    nvs_mock_t *m = (nvs_mock_t *)user;
    if (!m->present[slot]) return IDENTITY_STORE_IO_NOT_FOUND;
    *record = m->slots[slot];
    return IDENTITY_STORE_IO_OK;
}

static identity_store_io_result_t mock_write(
    identity_store_slot_t slot, const identity_store_record_t *record, void *user) {
    nvs_mock_t *m = (nvs_mock_t *)user;
    m->writes++;
    if (m->fault == FAULT_COMMIT_FAIL) {
        m->injected++;
        return IDENTITY_STORE_IO_ERROR;
    }
    if (m->fault == FAULT_PARTIAL_WRITE) {
        // Simulate a torn write: only the first half of the record lands in NVS.
        memcpy(&m->slots[slot], record, sizeof(*record) / 2u);
        m->present[slot] = true;
        m->injected++;
        return IDENTITY_STORE_IO_ERROR;
    }
    m->slots[slot] = *record;
    m->present[slot] = true;
    return IDENTITY_STORE_IO_OK;
}

static identity_store_io_t mock_io(nvs_mock_t *m) {
    identity_store_io_t io = { .read = mock_read, .write = mock_write, .user = m };
    return io;
}

static void corrupt_crc(nvs_mock_t *m, identity_store_slot_t slot) {
    m->slots[slot].crc ^= 1u;
}

static void test_single_slot_corruption_falls_back(void) {
    nvs_mock_t m = { .rng = 1u };
    identity_store_io_t io = mock_io(&m);
    identity_store_record_t rec, loaded;

    assert(identity_store_save(&io, "defc", 0x0001u, 0x0002u, &rec) == IDENTITY_STORE_OK);
    assert(identity_store_save(&io, "abcd", 0x0004u, 0x0008u, &rec) == IDENTITY_STORE_OK);
    assert(rec.sequence == 2u);
    assert(m.present[IDENTITY_STORE_SLOT_A] && m.present[IDENTITY_STORE_SLOT_B]);

    // Newest slot B damaged by CRC failure -> fall back to valid slot A.
    corrupt_crc(&m, IDENTITY_STORE_SLOT_B);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(loaded.sequence == 1u && loaded.value_mask == 0x0001u);
    assert(strcmp(loaded.short_id, "defc") == 0);

    // Reverse direction: slot A damaged -> use valid slot B.
    m.slots[IDENTITY_STORE_SLOT_B].crc = rec.crc;
    corrupt_crc(&m, IDENTITY_STORE_SLOT_A);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(loaded.sequence == 2u && loaded.value_mask == 0x0004u);
    assert(strcmp(loaded.short_id, "abcd") == 0);

    // Both slots corrupted -> explicit NOT_FOUND, never a bogus identity.
    corrupt_crc(&m, IDENTITY_STORE_SLOT_B);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_NOT_FOUND);
    puts("single-slot CRC fallback: PASS");
}

static void test_power_loss_never_double_bad(void) {
    nvs_mock_t m = { .rng = 20261225u };
    identity_store_io_t io = mock_io(&m);
    identity_store_record_t rec, loaded;

    assert(identity_store_save(&io, "defc", 0x0001u, 0x0002u, &rec) == IDENTITY_STORE_OK);
    const identity_store_record_t last_good = rec;

    // Torn write on the alternating target slot B: old slot A must survive.
    m.fault = FAULT_PARTIAL_WRITE;
    assert(identity_store_save(&io, "abcd", 0x0004u, 0x0008u, &rec) == IDENTITY_STORE_ERROR);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(identity_store_record_valid(&loaded));
    assert(loaded.sequence == last_good.sequence &&
           loaded.value_mask == last_good.value_mask &&
           strcmp(loaded.short_id, "defc") == 0);

    // Commit failure on next alternating target A: B is torn, A must stay intact.
    m.fault = FAULT_COMMIT_FAIL;
    assert(identity_store_save(&io, "wxyz", 0x0010u, 0x0020u, &rec) == IDENTITY_STORE_ERROR);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(loaded.sequence == last_good.sequence);

    // Faults cleared -> normal alternating save recovers sequence continuity.
    m.fault = FAULT_NONE;
    assert(identity_store_save(&io, "new1", 0x0100u, 0x0200u, &rec) == IDENTITY_STORE_OK);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    assert(loaded.sequence == last_good.sequence + 1u);
    assert(strcmp(loaded.short_id, "new1") == 0);

    // Repeated randomized power-loss cycles: at least one valid slot at every step.
    int torn = 0, commit_fail = 0;
    for (int i = 0; i < 100; i++) {
        const unsigned r = next_rand(&m) % 5u;
        m.fault = (r == 0u) ? FAULT_PARTIAL_WRITE
                : (r == 1u) ? FAULT_COMMIT_FAIL : FAULT_NONE;
        char sid[8];
        snprintf(sid, sizeof(sid), "s%03d", i);
        (void)identity_store_save(&io, sid, (uint32_t)(1u << (i % 16)), 0x000Fu, &rec);
        if (m.fault == FAULT_PARTIAL_WRITE) torn++;
        if (m.fault == FAULT_COMMIT_FAIL) commit_fail++;
        assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
        assert(identity_store_record_valid(&loaded));
    }
    assert(torn > 0 && commit_fail > 0);
    printf("power-loss recovery: PASS (100 cycles, torn=%d, commit_fail=%d)\n",
           torn, commit_fail);
}

// Mirrors refresh_tags() in main/identity_app.c using the real consensus API,
// to verify that edited masks survive a simulated reboot into the UI state.
static void render_my_tags(const consensus_profile_t *p, char *buf, size_t cap,
                           bool *tagged) {
    int n = snprintf(buf, cap, "MY VALUE TAGS  1/16\n\n");
    assert(n > 0);
    for (uint8_t id = 0; id < 8u; id++) {
        const bool set = consensus_profile_has_value(p, id);
        tagged[id] = set;
        const int w = snprintf(buf + n, cap - (size_t)n, "  [%c] %s\n",
                               set ? 'x' : ' ', consensus_value_name(id));
        assert(w > 0 && (size_t)n + (size_t)w < cap);
        n += w;
    }
}

static void test_edit_save_reboot_render(void) {
    nvs_mock_t m = { .rng = 7u };
    identity_store_io_t io = mock_io(&m);
    identity_store_record_t rec, loaded;

    // Boot 1: no NVS record -> default profile, saved as first slot.
    consensus_profile_t self;
    consensus_profile_init(&self);
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_NOT_FOUND);
    assert(consensus_profile_set_value(&self, 0u));
    assert(consensus_profile_set_value(&self, 2u));
    assert(consensus_profile_set_value(&self, 3u));
    assert(consensus_profile_set_interest(&self, 0u));
    assert(consensus_profile_set_interest(&self, 1u));
    assert(identity_store_save(&io, "defc", self.value_mask, self.interest_mask, &rec)
           == IDENTITY_STORE_OK);

    // Edit on MY TAGS page: clear tag 0, set tag 1, then request save.
    assert(consensus_profile_clear_value(&self, 0u));
    assert(consensus_profile_set_value(&self, 1u));
    assert(identity_store_save(&io, "defc", self.value_mask, self.interest_mask, &rec)
           == IDENTITY_STORE_OK);

    // Simulate reboot: wipe in-memory profile, restore from NVS, render UI state.
    memset(&self, 0, sizeof(self));
    char short_id[IDENTITY_STORE_SHORT_ID_MAX + 1u] = {0};
    assert(identity_store_load(&io, &loaded) == IDENTITY_STORE_OK);
    self.value_mask = loaded.value_mask;
    self.interest_mask = loaded.interest_mask;
    snprintf(short_id, sizeof(short_id), "%s", loaded.short_id);

    char tags[512];
    bool tagged[8] = {false};
    render_my_tags(&self, tags, sizeof(tags), tagged);
    assert(!tagged[0] && tagged[1] && tagged[2] && tagged[3] && !tagged[4]);
    assert(strcmp(short_id, "defc") == 0);
    puts("edit-save-reboot render: PASS");
}

int main(void) {
    test_single_slot_corruption_falls_back();
    test_power_loss_never_double_bad();
    test_edit_save_reboot_render();
    puts("Identity recovery: PASS");
    return 0;
}
