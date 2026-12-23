/* 入力選択、受信破棄、停止とGate期限の順序を検証する。 */
#include <assert.h>

#include "midi_control.h"
#include "note_playback.h"
#include "midi_input.h"
#include "note_manager.h"

static void test_selection(void)
{
    midi_input_t input = { .source = MIDI_INPUT_TRS };
    assert(midi_input_accepts(&input, MIDI_INPUT_TRS) && !midi_input_accepts(&input, MIDI_INPUT_USB));
    assert(!midi_input_update(&input, MIDI_INPUT_TRS, true));
    assert(!input.discarding);

    assert(midi_input_update(&input, MIDI_INPUT_USB, false));
    assert(input.source == MIDI_INPUT_USB && input.discarding);
    assert(!midi_input_accepts(&input, MIDI_INPUT_TRS) && !midi_input_accepts(&input, MIDI_INPUT_USB));
    midi_input_drained(&input, MIDI_INPUT_TRS);
    assert(input.discarding);
    midi_input_drained(&input, MIDI_INPUT_USB);
    assert(!input.discarding);
    assert(midi_input_accepts(&input, MIDI_INPUT_USB) && !midi_input_accepts(&input, MIDI_INPUT_TRS));

    assert(midi_input_update(&input, MIDI_INPUT_USB, true));
    assert(input.discarding);
    assert(!midi_input_update(&input, MIDI_INPUT_USB, false));
    assert(input.discarding);
    midi_input_drained(&input, MIDI_INPUT_USB);
    assert(!input.discarding);
    assert(midi_input_update(&input, MIDI_INPUT_TRS, true));
    assert(input.source == MIDI_INPUT_TRS && input.discarding);
}

static void test_stop_before_gate_deadline(bool usb_lost)
{
    const pitch_cv_config_t pitch = {36, 2.0f, 0.0f, 5.0f};
    midi_input_t input = { .source = usb_lost ? MIDI_INPUT_USB : MIDI_INPUT_TRS };
    midi_control_t midi;
    note_output_t notes;
    midi_parser_t parser;
    midi_event_t event;
    midi_control_init(&midi);
    note_playback_init(&notes, &pitch);
    midi_parser_init(&parser);

    assert(!midi_parser_process_byte(&parser, 0x90, &event));
    assert(!midi_parser_process_byte(&parser, 60, &event));
    assert(midi_parser_process_byte(&parser, 100, &event));
    assert(!midi_parser_process_byte(&parser, 62, &event));

    midi.bend = 16383;
    midi.assign_value = 64;
    midi.mod_value = 64;
    midi.assign_filtered_q16 = 64u << 16;
    note_playback_on(&notes, 60, NOTE_OUTPUT_RETRIGGER, 1000, 0);
    note_output_select_pitch(&notes, 60, false, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT,
                 GLIDE_CURVE_LINEAR, midi.bend, 0);
    note_playback_on(&notes, 72, NOTE_OUTPUT_RETRIGGER, 1000, 100);
    note_output_select_pitch(&notes, 72, true, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT,
                 GLIDE_CURVE_LINEAR, midi.bend, 100);
    assert(notes.pending && notes.glide.moving);
    uint16_t held_code = notes.glide.last_code;

    if (!usb_lost) {
        assert(!midi_input_update(&input, MIDI_INPUT_TRS, true));
        assert(notes.pending && notes.glide.moving && midi.bend == 16383);
    }
    assert(midi_input_update(&input, MIDI_INPUT_USB, usb_lost));
    note_output_action_t out = midi_control_stop_input(&midi, &notes);
    assert(!out.gate_high && !out.pitch_changed);
    midi_parser_init(&parser);

    assert(input.discarding);
    assert(!note_output_poll(&notes, 1100).gate_changed);
    assert(!note_manager_has_active_notes() && !notes.pending && !notes.gate_high);
    assert(!notes.glide.active && !notes.glide.moving);
    assert(notes.glide.last_code == held_code);
    assert(midi.bend == 8192 && midi.mod_value == 0);
    assert(midi.assign_value == 0 && midi.assign_filtered_q16 == 0);
    assert(!note_output_update_pitch(&notes, midi.bend, 1200, true).changed);

    assert(!midi_parser_process_byte(&parser, 100, &event));
    assert(!midi_parser_process_byte(&parser, 60, &event));
    midi_input_drained(&input, MIDI_INPUT_USB);
    assert(note_playback_on(&notes, 60, NOTE_OUTPUT_LEGATO, 1000, 1300).gate_high);
    assert(!note_output_poll(&notes, 2000).gate_changed && !notes.pending);
}

typedef struct {
    unsigned remaining[2];
    midi_input_source_t seen[16];
    unsigned count;
} receive_probe_t;

static bool poll_probe(void *context, midi_input_source_t port)
{
    receive_probe_t *probe = context;
    if (!probe->remaining[port]) return false;
    --probe->remaining[port];
    probe->seen[probe->count++] = port;
    return true;
}

static void test_merge_foundation(void)
{
    midi_input_t input = {.source = MIDI_INPUT_TRS};
    assert(midi_input_update(&input, MIDI_INPUT_MERGE, false));
    assert(!midi_input_accepts(&input, MIDI_INPUT_TRS) && !midi_input_accepts(&input, MIDI_INPUT_USB));
    midi_input_drained(&input, MIDI_INPUT_TRS);
    assert(midi_input_accepts(&input, MIDI_INPUT_TRS) && !midi_input_accepts(&input, MIDI_INPUT_USB));
    midi_input_drained(&input, MIDI_INPUT_USB);
    assert(midi_input_accepts(&input, MIDI_INPUT_USB));
    assert(!midi_input_update(&input, MIDI_INPUT_MERGE, true));
    assert(midi_input_storage_draining(&input, true));
    assert(!midi_input_storage_draining(&input, false));
    assert(midi_input_accepts(&input, MIDI_INPUT_TRS) && !midi_input_accepts(&input, MIDI_INPUT_USB));

    receive_probe_t probe = {.remaining = {12, 12}};
    midi_input_poll_pair(&input, 8, poll_probe, &probe);
    assert(probe.count == 16 && probe.remaining[0] == 4 && probe.remaining[1] == 4);
    for (unsigned i = 0; i < 16; ++i) assert(probe.seen[i] == (midi_input_source_t)(i % 2));
    probe = (receive_probe_t){.remaining = {1, 12}};
    midi_input_poll_pair(&input, 8, poll_probe, &probe);
    assert(probe.count == 9 && probe.remaining[0] == 0 && probe.remaining[1] == 4);
}

static void test_cross_port_retrigger(void)
{
    const pitch_cv_config_t pitch = {36, 2.0f, 0.0f, 5.0f};
    note_output_t notes;
    note_playback_init(&notes, &pitch);
    assert(note_playback_on_from(MIDI_INPUT_TRS, &notes, 60, NOTE_OUTPUT_RETRIGGER, 1000, 0).gate_high);
    assert(!note_playback_on_from(MIDI_INPUT_USB, &notes, 60, NOTE_OUTPUT_RETRIGGER, 1000, 1).gate_changed);
    assert(!notes.pending && notes.gate_high);
    assert(!note_playback_off_from(MIDI_INPUT_USB, &notes, 60, 8192).gate_changed);
    assert(notes.gate_high && note_manager_active_count() == 1);
    assert(note_playback_off_from(MIDI_INPUT_TRS, &notes, 60, 8192).gate_changed);
    assert(!notes.gate_high);
}

int main(void)
{
    test_selection();
    test_merge_foundation();
    test_cross_port_retrigger();
    test_stop_before_gate_deadline(false);
    test_stop_before_gate_deadline(true);
    return 0;
}
