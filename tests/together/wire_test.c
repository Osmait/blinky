// Messages go and come back equal, and the ones that are wrong are refused.
#include "together/wire.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define SESSION 77U

static void put_head(bk_wire_writer *writer, uint32_t kind, uint32_t people) {
    bk_wire_write_head(writer, kind, SESSION);
    bk_wire_write(writer, people);
    for (uint32_t index = 0; index < people; index += 1) bk_wire_write_long(writer, 100U + index);
}

static uint32_t check(const bk_wire_writer *writer) {
    return bk_wire_check(writer->bytes, writer->at, SESSION);
}

static void test_numbers_come_back(void) {
    static const uint32_t numbers[] = {0, 1, 127, 128, 16383, 16384, 1U << 28U, UINT32_MAX};
    uint8_t bytes[64];
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    for (uint32_t index = 0; index < 8; index += 1) bk_wire_write(&writer, numbers[index]);
    bk_wire_write_long(&writer, UINT64_MAX - 5U);
    bk_wire_reader reader = {.bytes = bytes, .size = writer.at};
    for (uint32_t index = 0; index < 8; index += 1) {
        TEST_CHECK(bk_wire_read(&reader) == numbers[index]);
    }
    TEST_CHECK(bk_wire_read_long(&reader) == UINT64_MAX - 5U);
    TEST_CHECK(!reader.is_wrong);
    TEST_CHECK(bk_wire_read(&reader) == 0);
    TEST_CHECK(reader.is_wrong);
    static const uint8_t large[] = {0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0};
    static const uint8_t endless[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    reader = (bk_wire_reader){.bytes = large, .size = sizeof(large)};
    TEST_CHECK(bk_wire_read(&reader) == 0 && reader.is_wrong);
    reader = (bk_wire_reader){.bytes = endless, .size = sizeof(endless)};
    TEST_CHECK(bk_wire_read(&reader) == 0 && reader.is_wrong);
    static const uint8_t endless_zero[] = {0x80, 0x80, 0x80, 0x80, 0x80};
    reader = (bk_wire_reader){.bytes = endless_zero, .size = sizeof(endless_zero)};
    TEST_CHECK(bk_wire_read(&reader) == 0 && reader.is_wrong);
}

static void test_edits_come_back(void) {
    static const bk_wire_edit edits[] = {
        {.kind = BK_WIRE_WRITE, .count = 9, .size = 3, .other = BK_WIRE_NOBODY, .key = 7},
        {.kind = BK_WIRE_WRITE, .count = 12, .size = 3, .other = 1, .other_count = 300, .key = 1},
        {.kind = BK_WIRE_WRITE, .count = 15, .size = 3, .is_after_own = true, .starts = true},
        {.kind = BK_WIRE_DELETE, .person = 1, .size = 500, .other_count = 4, .starts = true},
        {.kind = BK_WIRE_OFF, .person = 1, .count = 500, .size = 20, .other = 1, .other_count = 9},
        {.kind = BK_WIRE_ON, .person = 1, .count = 501, .size = 20, .other = 1, .other_count = 9},
    };
    uint8_t bytes[256];
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    put_head(&writer, BK_WIRE_EDITS, 2);
    for (uint32_t index = 0; index < 6; index += 1) {
        bk_wire_write_edit(&writer, &edits[index]);
        if (edits[index].kind != BK_WIRE_WRITE) continue;
        bk_wire_write_bytes(&writer, (const uint8_t *)"\xC3\xB1o", 3);
    }
    TEST_CHECK(check(&writer) == BK_WIRE_EDITS);
    TEST_CHECK(bk_wire_check(bytes, writer.at, SESSION + 1U) == BK_WIRE_WRONG);
    const bk_wire_head head = bk_wire_head_read(bytes, writer.at);
    TEST_CHECK(head.people_count == 2);
    TEST_CHECK(bk_wire_person(bytes, &head, 1) == 101);
    bk_wire_reader reader = {.bytes = bytes, .size = writer.at, .at = head.body_at};
    for (uint32_t index = 0; index < 6; index += 1) {
        const bk_wire_edit edit = bk_wire_read_edit(&reader);
        TEST_CHECK(edit.kind == edits[index].kind);
        TEST_CHECK(edit.person == edits[index].person);
        TEST_CHECK(edit.count == edits[index].count);
        TEST_CHECK(edit.size == edits[index].size);
        TEST_CHECK(edit.starts == edits[index].starts);
        TEST_CHECK(edit.key == edits[index].key);
        if (edit.is_after_own) TEST_CHECK(edit.other_count == edit.count - 1U);
        if (!edit.is_after_own) TEST_CHECK(edit.other == edits[index].other);
        if (!edit.is_after_own) TEST_CHECK(edit.other_count == edits[index].other_count);
        if (edit.kind == BK_WIRE_WRITE) TEST_CHECK(memcmp(edit.text, "\xC3\xB1o", 3) == 0);
    }
    TEST_CHECK(reader.at == writer.at);
    // A message that is cut is never good, unless it ends between two edits.
    uint32_t good = 0;
    for (uint32_t size = 0; size < writer.at; size += 1) {
        good += bk_wire_check(bytes, size, SESSION) == BK_WIRE_EDITS ? 1U : 0U;
    }
    TEST_CHECK(good == 6);
}

static uint32_t check_edit(const bk_wire_edit *edit, const char *text) {
    uint8_t bytes[128];
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    put_head(&writer, BK_WIRE_EDITS, 2);
    bk_wire_write_edit(&writer, edit);
    bk_wire_write_bytes(&writer, (const uint8_t *)text, (uint32_t)strlen(text));
    return check(&writer);
}

static void test_wrong_edits_are_refused(void) {
    const bk_wire_edit good = {.size = 2, .other = BK_WIRE_NOBODY, .key = 1};
    TEST_CHECK(check_edit(&good, "ab") == BK_WIRE_EDITS);
    TEST_CHECK(check_edit(&good, "a\r") == BK_WIRE_WRONG);
    TEST_CHECK(check_edit(&good, "a\xC3") == BK_WIRE_WRONG);
    TEST_CHECK(check_edit(&good, "\xB1"
                                 "a") == BK_WIRE_WRONG);
    TEST_CHECK(check_edit(&good, "abc") == BK_WIRE_WRONG);
    bk_wire_edit edit = good;
    edit.person = 2;
    TEST_CHECK(check_edit(&edit, "ab") == BK_WIRE_WRONG);
    edit = good;
    edit.key = 0;
    TEST_CHECK(check_edit(&edit, "ab") == BK_WIRE_WRONG);
    edit.key = UINT32_MAX - 1U;
    TEST_CHECK(check_edit(&edit, "ab") == BK_WIRE_WRONG);
    edit = good;
    edit.count = UINT32_MAX - 1U;
    TEST_CHECK(check_edit(&edit, "ab") == BK_WIRE_WRONG);
    edit = good;
    edit.other = 2;
    TEST_CHECK(check_edit(&edit, "ab") == BK_WIRE_WRONG);
    edit = (bk_wire_edit){.size = 2, .is_after_own = true};
    TEST_CHECK(check_edit(&edit, "ab") == BK_WIRE_WRONG);
    edit = (bk_wire_edit){.kind = BK_WIRE_OFF, .count = 4, .size = 3, .other_count = 1};
    TEST_CHECK(check_edit(&edit, "") == BK_WIRE_EDITS);
    edit.other_count = 2;
    TEST_CHECK(check_edit(&edit, "") == BK_WIRE_WRONG);
    edit = (bk_wire_edit){.kind = BK_WIRE_DELETE, .size = 3, .other = 2};
    TEST_CHECK(check_edit(&edit, "") == BK_WIRE_WRONG);
    edit = (bk_wire_edit){.kind = BK_WIRE_DELETE, .size = 3, .other_count = UINT32_MAX - 2U};
    TEST_CHECK(check_edit(&edit, "") == BK_WIRE_WRONG);
}

static void test_the_other_kinds(void) {
    uint8_t bytes[1024];
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    put_head(&writer, BK_WIRE_SEEN, 3);
    for (uint32_t index = 0; index < 3; index += 1) bk_wire_write(&writer, 1000U * index);
    TEST_CHECK(check(&writer) == BK_WIRE_SEEN);
    bk_wire_write(&writer, 1);
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);

    writer.at = 0;
    put_head(&writer, BK_WIRE_CURSORS, 1);
    bk_wire_write(&writer, 5);
    bk_wire_write(&writer, 3);
    bk_wire_write_bytes(&writer, (const uint8_t *)"Ana", 3);
    bk_wire_write(&writer, 1);
    bk_wire_write(&writer, 0);
    bk_wire_write(&writer, 1);
    bk_wire_write(&writer, 40);
    TEST_CHECK(check(&writer) == BK_WIRE_CURSORS);
    for (uint32_t size = 0; size < writer.at; size += 1) {
        TEST_CHECK(bk_wire_check(bytes, size, SESSION) == BK_WIRE_WRONG);
    }
    writer.at -= 2;
    bk_wire_write(&writer, 2); // The same person, and the place is before the letter.
    bk_wire_write(&writer, 40);
    TEST_CHECK(check(&writer) == BK_WIRE_CURSORS);
    writer.at -= 2;
    bk_wire_write(&writer, 3); // There is only one person.
    bk_wire_write(&writer, 40);
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);

    // A list of people that would end after the message, and more of them than an edit may name.
    writer.at = 0;
    bk_wire_write_head(&writer, BK_WIRE_SEEN, SESSION);
    bk_wire_write(&writer, UINT32_MAX);
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);
    writer.at = 0;
    put_head(&writer, BK_WIRE_EDITS, BK_WIRE_PEOPLE_MAX + 1U);
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);
    writer.at = 0;
    bk_wire_write_head(&writer, BK_WIRE_SEEN, SESSION);
    bk_wire_write(&writer, 1);
    bk_wire_write_long(&writer, 0); // Nobody has this number.
    bk_wire_write(&writer, 1);
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);
}

static uint32_t check_saving(uint32_t people, const bk_wire_saving *newline) {
    uint8_t bytes[128];
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    put_head(&writer, BK_WIRE_SAVING, people);
    bk_wire_write(&writer, newline->person == BK_WIRE_NOBODY ? 0 : newline->person + 1U);
    if (newline->person != BK_WIRE_NOBODY) {
        bk_wire_write(&writer, newline->count);
        bk_wire_write(&writer, newline->value);
    }
    bk_wire_write_saving(&writer, &(bk_wire_saving){.person = BK_WIRE_NOBODY});
    for (uint32_t size = 0; size < writer.at; size += 1) {
        TEST_CHECK(bk_wire_check(bytes, size, SESSION) == BK_WIRE_WRONG);
    }
    const uint32_t kind = check(&writer);
    bytes[0] = 1; // The version of before did not have it.
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);
    bytes[0] = BK_WIRE_VERSION;
    bk_wire_write(&writer, 0); // Something after its end.
    TEST_CHECK(check(&writer) == BK_WIRE_WRONG);
    return kind;
}

static void test_how_it_is_saved(void) {
    bk_wire_saving saving = {.person = 1, .count = UINT32_MAX, .value = 1};
    TEST_CHECK(check_saving(2, &saving) == BK_WIRE_SAVING);
    TEST_CHECK(check_saving(1, &saving) == BK_WIRE_WRONG); // Who is it?
    TEST_CHECK(check_saving(BK_WIRE_SAVING_COUNT + 1U, &saving) == BK_WIRE_WRONG);
    saving.value = 2;
    TEST_CHECK(check_saving(2, &saving) == BK_WIRE_WRONG);
    saving = (bk_wire_saving){.person = 1, .count = 0, .value = 1};
    TEST_CHECK(check_saving(2, &saving) == BK_WIRE_WRONG);
    saving = (bk_wire_saving){.person = BK_WIRE_NOBODY};
    TEST_CHECK(check_saving(1, &saving) == BK_WIRE_SAVING);
    TEST_CHECK(check_saving(0, &saving) == BK_WIRE_WRONG);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_numbers_come_back),
        TEST_CASE(test_edits_come_back),
        TEST_CASE(test_wrong_edits_are_refused),
        TEST_CASE(test_the_other_kinds),
        TEST_CASE(test_how_it_is_saved),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
