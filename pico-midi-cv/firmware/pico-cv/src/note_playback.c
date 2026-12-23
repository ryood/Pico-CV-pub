/* 通常演奏の物理押鍵イベントを選音・発音指示に変換する。 */
#include "note_playback.h"
#include "note_manager.h"

void note_playback_init(note_output_t *output, const pitch_cv_config_t *config)
{
    note_manager_init();
    note_output_init(output, config);
}

note_output_action_t note_playback_on(note_output_t *output, uint8_t note,
    uint32_t mode, uint32_t low_us, uint64_t now_us)
{
    return note_playback_on_from(MIDI_INPUT_TRS, output, note, mode, low_us, now_us);
}

note_output_action_t note_playback_on_from(midi_input_source_t origin, note_output_t *output, uint8_t note,
    uint32_t mode, uint32_t low_us, uint64_t now_us)
{
    uint8_t previous = 0;
    bool overlap = note_manager_current_note(&previous);
    size_t count = note_manager_active_count();

    if (!note_manager_note_on_from(origin, note)) {
        return (note_output_action_t){0};
    }

    /* 重複Onも優先音になるが、押鍵数が増えないため再発音しない。 */
    bool retrigger = overlap && mode == NOTE_OUTPUT_RETRIGGER &&
                     note_manager_active_count() > count;
    return note_output_select(output, note, !overlap || previous != note,
                              retrigger, low_us, now_us);
}

note_output_action_t note_playback_off(note_output_t *output, uint8_t note, uint16_t bend)
{
    return note_playback_off_from(MIDI_INPUT_TRS, output, note, bend);
}

note_output_action_t note_playback_off_from(midi_input_source_t origin, note_output_t *output, uint8_t note, uint16_t bend)
{
    uint8_t previous = 0;
    uint8_t next;
    bool had_previous = note_manager_current_note(&previous);

    if (!note_manager_note_off_from(origin, note)) {
        return (note_output_action_t){0};
    }
    if (!note_manager_current_note(&next)) {
        return note_output_stop(output, bend);
    }
    if (had_previous && previous != next) {
        return note_output_select(output, next, true, false, 0, 0);
    }
    return (note_output_action_t){0};
}

note_output_action_t note_playback_release_source(note_output_t *output,
    midi_input_source_t origin, uint16_t bend)
{
    uint8_t previous = 0, next;
    midi_input_source_t owner;
    bool was_owner = note_manager_current_note(&previous) &&
        note_manager_origin(previous, &owner) && owner == origin;
    if (!note_manager_clear_source(origin) || !was_owner) return (note_output_action_t){0};
    if (!note_manager_current_note(&next)) return note_output_stop(output, bend);
    if (output->pending) {
        /* 失効したLOW期限から発音させず、残存音を即時に選び直す。 */
        (void)note_output_end_pulse(output, bend);
        return note_output_select(output, next, true, false, 0, 0);
    }
    return note_output_select(output, next, previous != next, false, 0, 0);
}

note_output_action_t note_playback_clear(note_output_t *output, uint16_t bend)
{
    note_manager_clear();
    return note_output_stop(output, bend);
}

bool note_playback_is_stopped(const note_output_t *output)
{
    return !note_manager_has_active_notes() && !note_output_is_playing(output) &&
           !output->gate_high && !output->pending;
}
