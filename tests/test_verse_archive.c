// tests/test_verse_archive.c
// Host tests for the "My Verse Scroll" archive.
//
// Review decision (issue #10): the archive keeps its own storage namespace,
// writes A/B snapshots with a CRC, and never shares a key with the identity
// record. These tests cover the recovery behaviour the device depends on.
#include "verse_archive.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// A fake device with two NVS-like slots.
typedef struct {
    verse_archive_record_t slot[2];
    bool present[2];
    unsigned writes;
    unsigned reads;
    // When set, the next write to this slot is silently dropped, which
    // models a power loss in the middle of a write.
    bool drop_next_write;
    int drop_slot;
} fake_device_t;

static verse_archive_io_result_t fake_read(verse_archive_slot_t slot,
                                           verse_archive_record_t *record,
                                           void *user)
{
    fake_device_t *device = (fake_device_t *)user;
    device->reads++;
    if (!device->present[slot]) {
        return VERSE_ARCHIVE_IO_NOT_FOUND;
    }
    *record = device->slot[slot];
    return VERSE_ARCHIVE_IO_OK;
}

static verse_archive_io_result_t fake_write(verse_archive_slot_t slot,
                                            const verse_archive_record_t *record,
                                            void *user)
{
    fake_device_t *device = (fake_device_t *)user;
    device->writes++;
    if (device->drop_next_write && device->drop_slot == (int)slot) {
        device->drop_next_write = false;
        return VERSE_ARCHIVE_IO_OK;
    }
    device->slot[slot] = *record;
    device->present[slot] = true;
    return VERSE_ARCHIVE_IO_OK;
}

static verse_archive_io_t make_io(fake_device_t *device)
{
    verse_archive_io_t io;
    io.read = fake_read;
    io.write = fake_write;
    io.user = device;
    return io;
}

static void make_entry(verse_archive_entry_t *entry, uint32_t seed,
                       const char *summary)
{
    memset(entry, 0, sizeof(*entry));
    entry->seed = seed;
    entry->serial = 0u;
    entry->ending = 0u;
    entry->turn = 16u;
    memcpy(entry->mbti, "INFP", 5);
    snprintf(entry->summary, sizeof(entry->summary), "%s", summary);
}

static void test_empty_archive(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_record_t record;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    const verse_archive_result_t result = verse_archive_load(&io, &record, &source);
    // Nothing stored yet: the caller gets an empty, valid archive.
    assert(result == VERSE_ARCHIVE_NOT_FOUND);
    assert(record.count == 0u);
    assert(record.magic == VERSE_ARCHIVE_MAGIC);
    assert(record.next_serial == 1u);
    assert(source == VERSE_ARCHIVE_SOURCE_NONE);
    assert(verse_archive_record_valid(&record));
}

static void test_append_and_reload(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    make_entry(&entry, 111u, "第1世 INFP");
    verse_archive_record_t record;
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    assert(record.count == 1u);
    assert(record.entries[0].seed == 111u);
    assert(record.entries[0].serial == 1u);
    assert(strcmp(record.entries[0].summary, "第1世 INFP") == 0);
    assert(strcmp(record.entries[0].mbti, "INFP") == 0);

    // The entry survives a reload.
    verse_archive_record_t reloaded;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    assert(verse_archive_load(&io, &reloaded, &source) == VERSE_ARCHIVE_OK);
    assert(reloaded.count == 1u);
    assert(reloaded.entries[0].seed == 111u);
    assert(source != VERSE_ARCHIVE_SOURCE_NONE);
}

static void test_slots_alternate(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;

    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    // The first write lands in slot A, because no slot held a record yet.
    assert(device.present[0]);
    assert(!device.present[1]);

    make_entry(&entry, 2u, "two");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    // The second write must land in slot B, keeping slot A intact.
    assert(device.present[0]);
    assert(device.present[1]);
    assert(device.slot[0].count == 1u);
    assert(device.slot[1].count == 2u);

    make_entry(&entry, 3u, "three");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    // The third write goes back to slot A.
    assert(device.slot[0].count == 3u);
    assert(device.slot[1].count == 2u);
}

static void test_recovery_from_damaged_slot(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;
    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    make_entry(&entry, 2u, "two");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    // Now slot A holds one entry and slot B holds two.

    // Corrupt the newest slot.
    device.slot[1].count = 0xDEADBEEFu;
    verse_archive_record_t reloaded;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    assert(verse_archive_load(&io, &reloaded, &source) == VERSE_ARCHIVE_OK);
    // The older, intact copy takes over.
    assert(reloaded.count == 1u);
    assert(source == VERSE_ARCHIVE_SOURCE_A);

    // A CRC break is detected too.
    device.slot[1].count = 2u;
    device.slot[1].crc ^= 0x01u;
    assert(verse_archive_load(&io, &reloaded, &source) == VERSE_ARCHIVE_OK);
    assert(reloaded.count == 1u);
}

static void test_both_slots_damaged_returns_empty(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;
    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    make_entry(&entry, 2u, "two");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);

    device.slot[0].crc ^= 0x01u;
    device.slot[1].crc ^= 0x01u;

    verse_archive_record_t reloaded;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    const verse_archive_result_t result =
        verse_archive_load(&io, &reloaded, &source);
    // Both copies are unusable: the archive reports "not found" and hands
    // back an empty archive rather than a fabricated one.
    assert(result == VERSE_ARCHIVE_NOT_FOUND);
    assert(reloaded.count == 0u);
    assert(source == VERSE_ARCHIVE_SOURCE_NONE);
}

static void test_newest_sequence_wins(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;
    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    make_entry(&entry, 2u, "two");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);

    verse_archive_record_t reloaded;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    assert(verse_archive_load(&io, &reloaded, &source) == VERSE_ARCHIVE_OK);
    assert(reloaded.count == 2u);
    assert(source == VERSE_ARCHIVE_SOURCE_B);
}

static void test_serial_never_reused(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;
    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    assert(record.entries[0].serial == 1u);
    make_entry(&entry, 2u, "two");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    assert(record.entries[1].serial == 2u);

    // Clearing the archive resets the entries but must not hand out a serial
    // that was already used.
    assert(verse_archive_clear(&io, &record) == VERSE_ARCHIVE_OK);
    assert(record.count == 0u);
    make_entry(&entry, 3u, "three");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
    assert(record.entries[0].serial == 1u);
}

static void test_archive_is_bounded(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;
    for (unsigned i = 0; i < VERSE_ARCHIVE_MAX + 4u; i++) {
        char summary[VERSE_ARCHIVE_SUMMARY_MAX];
        snprintf(summary, sizeof(summary), "life %u", i);
        make_entry(&entry, 100u + i, summary);
        assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);
        assert(record.count <= VERSE_ARCHIVE_MAX);
    }
    assert(record.count == VERSE_ARCHIVE_MAX);

    // The newest entry is kept and the oldest was dropped.
    assert(record.entries[VERSE_ARCHIVE_MAX - 1u].seed
           == 100u + VERSE_ARCHIVE_MAX + 3u);
    assert(record.entries[0].seed == 100u + 4u);
}

static void test_dropped_write_keeps_previous_copy(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_entry_t entry;
    verse_archive_record_t record;
    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);

    // The next write is lost, as it would be during a power failure.
    device.drop_next_write = true;
    device.drop_slot = (int)VERSE_ARCHIVE_SLOT_B;
    make_entry(&entry, 2u, "two");
    assert(verse_archive_append(&io, &entry, &record) == VERSE_ARCHIVE_OK);

    // The archive still holds the first life.
    verse_archive_record_t reloaded;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    assert(verse_archive_load(&io, &reloaded, &source) == VERSE_ARCHIVE_OK);
    assert(reloaded.count == 1u);
    assert(reloaded.entries[0].seed == 1u);
}

static void test_sequence_comparison(void)
{
    assert(verse_archive_sequence_newer(2u, 1u));
    assert(!verse_archive_sequence_newer(1u, 2u));
    assert(!verse_archive_sequence_newer(5u, 5u));
    // A wrapped counter still compares correctly.
    assert(verse_archive_sequence_newer(0u, 0xFFFFFFFFu));
    assert(!verse_archive_sequence_newer(0xFFFFFFFFu, 0u));
}

static void test_invalid_arguments(void)
{
    fake_device_t device;
    memset(&device, 0, sizeof(device));
    verse_archive_io_t io = make_io(&device);

    verse_archive_record_t record;
    assert(verse_archive_load(NULL, &record, NULL) == VERSE_ARCHIVE_INVALID_ARGUMENT);
    assert(verse_archive_load(&io, NULL, NULL) == VERSE_ARCHIVE_INVALID_ARGUMENT);

    verse_archive_io_t broken;
    memset(&broken, 0, sizeof(broken));
    assert(verse_archive_load(&broken, &record, NULL)
           == VERSE_ARCHIVE_INVALID_ARGUMENT);

    verse_archive_entry_t entry;
    make_entry(&entry, 1u, "one");
    assert(verse_archive_append(NULL, &entry, &record)
           == VERSE_ARCHIVE_INVALID_ARGUMENT);
    assert(verse_archive_append(&io, NULL, &record)
           == VERSE_ARCHIVE_INVALID_ARGUMENT);
    assert(verse_archive_append(&broken, &entry, &record)
           == VERSE_ARCHIVE_INVALID_ARGUMENT);

    assert(!verse_archive_record_valid(NULL));
    assert(verse_archive_clear(NULL, &record) == VERSE_ARCHIVE_INVALID_ARGUMENT);
}

static void test_record_validity(void)
{
    verse_archive_record_t record;
    memset(&record, 0, sizeof(record));
    record.magic = VERSE_ARCHIVE_MAGIC;
    record.version = VERSE_ARCHIVE_VERSION;
    record.count = 0u;
    record.next_serial = 1u;
    record.crc = 0u;
    assert(!verse_archive_record_valid(&record));

    record.crc = 0x12345678u;
    assert(!verse_archive_record_valid(&record));

    // A count beyond the bound is refused.
    record.count = VERSE_ARCHIVE_MAX + 1u;
    assert(!verse_archive_record_valid(&record));
}

int main(void)
{
    test_empty_archive();
    test_append_and_reload();
    test_slots_alternate();
    test_recovery_from_damaged_slot();
    test_both_slots_damaged_returns_empty();
    test_newest_sequence_wins();
    test_serial_never_reused();
    test_archive_is_bounded();
    test_dropped_write_keeps_previous_copy();
    test_sequence_comparison();
    test_invalid_arguments();
    test_record_validity();
    printf("verse archive: PASS\n");
    return 0;
}
