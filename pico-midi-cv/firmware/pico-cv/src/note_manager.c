/* MIDIノートの押下状態と押下順をHardware非依存で管理する。 */
#include "note_manager.h"

#include <string.h>

static note_press_list_t presses;
static uint8_t active_notes[MIDI_NOTE_COUNT];
static size_t active_count;

void note_manager_snapshot(note_press_list_t *list)
{
    memcpy(list->keys, presses.keys, presses.count);
    list->count = presses.count;
}

size_t note_press_project(const note_press_list_t *list, uint8_t *notes)
{
    uint8_t seen[MIDI_NOTE_COUNT / 8u] = {0};
    size_t first = MIDI_NOTE_COUNT;
    for (size_t i = list->count; i != 0; --i) {
        uint8_t note = list->keys[i - 1u] & 0x7fu;
        uint8_t bit = (uint8_t)(1u << (note % 8u));
        if (seen[note / 8u] & bit) continue;
        seen[note / 8u] |= bit;
        notes[--first] = note;
    }
    size_t count = MIDI_NOTE_COUNT - first;
    memmove(notes, notes + first, count);
    return count;
}

bool note_press_origin(const note_press_list_t *list, uint8_t note, midi_input_source_t *origin)
{
    for (size_t i = list->count; i != 0; --i) {
        uint8_t key = list->keys[i - 1u];
        if ((key & 0x7fu) != note) continue;
        *origin = (midi_input_source_t)(key >> 7);
        return true;
    }
    return false;
}

bool note_manager_origin(uint8_t note, midi_input_source_t *origin)
{
    return note_press_origin(&presses, note, origin);
}

size_t note_press_clear_source(note_press_list_t *list, midi_input_source_t source)
{
    if (!midi_input_is_port(source)) return 0;
    size_t remaining = 0;
    for (size_t i = 0; i < list->count; ++i)
        if (((unsigned)list->keys[i] >> 7) != (unsigned)source)
            list->keys[remaining++] = list->keys[i];
    size_t removed = list->count - remaining;
    list->count = remaining;
    return removed;
}

void note_manager_init(void)
{
    note_manager_clear();
}

static size_t find_press(uint8_t key)
{
    size_t index = 0;
    while (index < presses.count && presses.keys[index] != key) ++index;
    return index;
}

bool note_manager_note_on_from(midi_input_source_t source, uint8_t note)
{
    if (!midi_input_is_port(source) || note >= MIDI_NOTE_COUNT) return false;
    uint8_t key = (uint8_t)((unsigned)source << 7) | note;
    size_t index = find_press(key);
    if (index < presses.count) {
        memmove(presses.keys + index, presses.keys + index + 1u, presses.count - index - 1u);
        --presses.count;
    }
    if (presses.count == sizeof(presses.keys)) return false;
    presses.keys[presses.count++] = key;
    active_count = note_press_project(&presses, active_notes);
    return true;
}

bool note_manager_note_off_from(midi_input_source_t source, uint8_t note)
{
    if (!midi_input_is_port(source) || note >= MIDI_NOTE_COUNT) return false;
    uint8_t key = (uint8_t)((unsigned)source << 7) | note;
    size_t index = find_press(key);
    if (index == presses.count) return false;
    memmove(presses.keys + index, presses.keys + index + 1u, presses.count - index - 1u);
    --presses.count;
    active_count = note_press_project(&presses, active_notes);
    return true;
}

bool note_manager_note_on(uint8_t note)
{
    return note_manager_note_on_from(MIDI_INPUT_TRS, note);
}

bool note_manager_note_off(uint8_t note)
{
    return note_manager_note_off_from(MIDI_INPUT_TRS, note);
}

size_t note_manager_clear_source(midi_input_source_t source)
{
    size_t removed = note_press_clear_source(&presses, source);
    if (removed) active_count = note_press_project(&presses, active_notes);
    return removed;
}

void note_manager_clear(void)
{
    presses.count = 0;
    active_count = 0;
}

bool note_manager_has_active_notes(void)
{
    return active_count > 0;
}

size_t note_manager_active_count(void)
{
    return active_count;
}

const uint8_t *note_manager_active_notes(void)
{
    return active_notes;
}

bool note_manager_current_note(uint8_t *note)
{
    if (note == NULL || active_count == 0) {
        return false;
    }

    *note = active_notes[active_count - 1u];
    return true;
}

bool note_list_next_pitch(const uint8_t *notes, size_t count, uint8_t after,
                          bool descending, uint8_t *note, bool *wrapped)
{
    if (notes == NULL || note == NULL || wrapped == NULL || count == 0 || after >= MIDI_NOTE_COUNT) return false;

    /* 下降時は大小を反転したキーで、昇順と同じ探索を行う。 */
    unsigned pivot = descending ? 127u - after : after;
    unsigned first = MIDI_NOTE_COUNT;
    unsigned next = MIDI_NOTE_COUNT;
    for (size_t i = 0; i < count; ++i) {
        unsigned key = descending ? 127u - notes[i] : notes[i];
        if (key < first) first = key;
        if (key > pivot && key < next) next = key;
    }
    *wrapped = next == MIDI_NOTE_COUNT;
    unsigned key = *wrapped ? first : next;
    *note = (uint8_t)(descending ? 127u - key : key);
    return true;
}

bool note_manager_next_pitch(uint8_t after, bool descending, uint8_t *note, bool *wrapped)
{
    return note_list_next_pitch(active_notes, active_count, after, descending, note, wrapped);
}

bool note_manager_note_at(size_t index, uint8_t *note)
{
    if (note == NULL || index >= active_count) return false;
    *note = active_notes[index];
    return true;
}

size_t note_manager_index_of(uint8_t note)
{
    size_t index = 0;
    while (index < active_count && active_notes[index] != note) ++index;
    return index;
}
