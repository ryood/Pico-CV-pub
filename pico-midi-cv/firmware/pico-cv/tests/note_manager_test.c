/* Note Managerの公開APIとLast Note Priorityをホスト上で検証する。 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "note_manager.h"

static uint8_t current_note(void)
{
    uint8_t note = 0;

    assert(note_manager_current_note(&note));
    return note;
}

static void test_initial_state(void)
{
    uint8_t note = 42;

    note_manager_init();
    assert(note_manager_active_count() == 0);
    assert(!note_manager_has_active_notes());
    assert(!note_manager_current_note(&note));
    assert(note == 42);
    assert(!note_manager_current_note(NULL));
}

static void test_single_note(void)
{
    note_manager_init();
    assert(note_manager_note_on(60));
    assert(note_manager_has_active_notes());
    assert(note_manager_active_count() == 1);
    assert(current_note() == 60);
    assert(note_manager_note_off(60));
    assert(!note_manager_has_active_notes());
    assert(note_manager_active_count() == 0);
}

static void test_last_note_priority(void)
{
    note_manager_init();
    assert(note_manager_note_on(60));
    assert(note_manager_note_on(64));
    assert(note_manager_note_on(67));
    assert(current_note() == 67);
    assert(note_manager_note_off(64));
    assert(current_note() == 67);
    assert(note_manager_note_off(67));
    assert(current_note() == 60);
    assert(note_manager_note_off(60));
    assert(!note_manager_has_active_notes());
}

static void test_duplicate_note_on(void)
{
    note_manager_init();
    assert(note_manager_note_on(60));
    assert(note_manager_note_on(64));
    assert(note_manager_note_on(60));
    assert(note_manager_active_count() == 2);
    assert(current_note() == 60);
    assert(note_manager_note_off(60));
    assert(current_note() == 64);
}

static void test_duplicate_current_note_on(void)
{
    note_manager_init();
    assert(note_manager_note_on(60));
    assert(note_manager_note_on(64));
    assert(note_manager_note_on(64));
    assert(note_manager_active_count() == 2);
    assert(current_note() == 64);
}

static void test_unmatched_note_off(void)
{
    note_manager_init();
    assert(note_manager_note_on(60));
    assert(note_manager_note_on(64));
    assert(!note_manager_note_off(67));
    assert(note_manager_active_count() == 2);
    assert(current_note() == 64);
    assert(note_manager_note_off(64));
    assert(current_note() == 60);
}

static void test_clear(void)
{
    uint8_t note = 0;

    note_manager_init();
    assert(note_manager_note_on(60));
    assert(note_manager_note_on(64));
    note_manager_clear();
    assert(note_manager_active_count() == 0);
    assert(!note_manager_has_active_notes());
    assert(!note_manager_current_note(&note));
}

static void test_boundaries(void)
{
    note_manager_init();
    assert(note_manager_note_on(0));
    assert(current_note() == 0);
    assert(note_manager_note_on(127));
    assert(current_note() == 127);
    assert(note_manager_note_off(127));
    assert(current_note() == 0);
    assert(note_manager_note_off(0));
    assert(!note_manager_has_active_notes());
    assert(!note_manager_note_on(128));
    assert(!note_manager_note_off(255));
}

static void test_maximum_capacity(void)
{
    unsigned int note;

    note_manager_init();
    for (note = 0; note < 128; ++note) {
        assert(note_manager_note_on((uint8_t)note));
    }
    assert(note_manager_active_count() == 128);
    assert(current_note() == 127);
    assert(note_manager_note_on(64));
    assert(note_manager_active_count() == 128);
    assert(current_note() == 64);
    assert(note_manager_note_off(64));
    assert(note_manager_active_count() == 127);
    assert(current_note() == 127);
    note_manager_clear();
    assert(note_manager_active_count() == 0);
    assert(!note_manager_has_active_notes());
}

static void test_two_inputs(void)
{
    note_manager_init();
    assert(note_manager_note_on_from(MIDI_INPUT_TRS, 60));
    assert(note_manager_note_on_from(MIDI_INPUT_TRS, 64));
    assert(note_manager_note_on_from(MIDI_INPUT_USB, 60));
    assert(note_manager_active_count() == 2);
    assert(note_manager_active_notes()[0] == 64 && note_manager_active_notes()[1] == 60);
    assert(note_manager_note_off_from(MIDI_INPUT_USB, 60));
    assert(note_manager_active_notes()[0] == 60 && note_manager_active_notes()[1] == 64);
    assert(note_manager_note_on_from(MIDI_INPUT_USB, 60));
    assert(note_manager_note_off_from(MIDI_INPUT_TRS, 60));
    assert(!note_manager_note_off_from(MIDI_INPUT_TRS, 60));
    assert(note_manager_active_count() == 2 && note_manager_active_notes()[1] == 60);
    assert(note_manager_note_on_from(MIDI_INPUT_USB, 60));
    assert(note_manager_clear_source(MIDI_INPUT_USB) == 1);
    assert(note_manager_active_count() == 1 && note_manager_active_notes()[0] == 64);

    note_manager_clear();
    for (unsigned note = 0; note < MIDI_NOTE_COUNT; ++note) {
        assert(note_manager_note_on_from(MIDI_INPUT_TRS, (uint8_t)note));
        assert(note_manager_note_on_from(MIDI_INPUT_USB, (uint8_t)note));
    }
    assert(note_manager_active_count() == MIDI_NOTE_COUNT);
    assert(note_manager_note_on_from(MIDI_INPUT_USB, 0));
    assert(note_manager_active_notes()[127] == 0);
    assert(note_manager_clear_source(MIDI_INPUT_USB) == MIDI_NOTE_COUNT);
    assert(note_manager_active_count() == MIDI_NOTE_COUNT && note_manager_active_notes()[127] == 127);
    assert(note_manager_clear_source(MIDI_INPUT_TRS) == MIDI_NOTE_COUNT);
    assert(!note_manager_has_active_notes());
}

int main(void)
{
    test_initial_state();
    test_single_note();
    test_last_note_priority();
    test_duplicate_note_on();
    test_duplicate_current_note_on();
    test_unmatched_note_off();
    test_clear();
    test_boundaries();
    test_maximum_capacity();
    test_two_inputs();
    puts("note_manager_test: all tests passed");
    return 0;
}
