/* 実機と共通のループ順序で入力確定・停止通知・出力期限を競合させる。 */
#include <assert.h>

#include "midi_loop.h"
#include "note_manager.h"
#include "note_playback.h"
#include "ui.h"

typedef enum {
    NO_USB_LOSS,
    BEFORE_RECEIVE,
    DURING_RECEIVE,
    DURING_GATE,
    DURING_GLIDE,
    AFTER_GATE_WRITE,
} loss_at_t;

typedef struct {
    ui_t ui;
    ui_settings_t settings;
    ui_event_t input;
    midi_input_t source;
    midi_control_t control;
    note_output_t notes;
    loss_at_t loss_at;
    bool stop_requested;
    bool old_trs_note_on;
    bool pitch_candidate_changed;
    uint16_t dac_code;
    uint16_t pitch_at_gate_rise;
    unsigned received, gate_rises, glide_writes, stops;
} fixture_t;

static void confirm(void *context)
{
    fixture_t *f = context;
    ui_confirm_midi_input(&f->ui, &f->input, &f->settings);
}

static void stop(void *context)
{
    fixture_t *f = context;
    if (midi_input_update(&f->source, f->settings.midi_input, f->stop_requested)) {
        ++f->stops;
        midi_control_stop_input(&f->control, &f->notes);
    }
    f->stop_requested = false;
}

static void receive(void *context)
{
    fixture_t *f = context;
    if (f->loss_at == DURING_RECEIVE) f->stop_requested = true;
    if (!f->source.discarding &&
        (f->source.source == MIDI_INPUT_TRS || !f->stop_requested)) {
        if (f->old_trs_note_on && f->source.source != MIDI_INPUT_TRS) return;
        ++f->received;
        if (f->old_trs_note_on) {
            note_playback_on(&f->notes, 84, NOTE_OUTPUT_RETRIGGER, 1000, 10000);
        }
    }
}

/* main.cの出力確定境界を模擬し、補間計算後に停止通知を挿入する。 */
static void commit_pitch(fixture_t *f, bool raise_gate, uint64_t now_us)
{
    if (f->source.source == MIDI_INPUT_USB && f->stop_requested) return;
    glide_t candidate;
    glide_output_t output = note_output_prepare_pitch(&f->notes, &candidate,
        f->control.bend, now_us, raise_gate);
    loss_at_t phase = raise_gate ? DURING_GATE : DURING_GLIDE;
    if (f->loss_at == phase) {
        f->pitch_candidate_changed = output.changed;
        f->stop_requested = true;
    }
    if (f->source.source == MIDI_INPUT_USB && f->stop_requested) return;

    if (output.changed) {
        f->dac_code = output.code;
        ++f->glide_writes;
    }
    if (raise_gate) {
        f->pitch_at_gate_rise = f->dac_code;
        ++f->gate_rises;
        if (f->loss_at == AFTER_GATE_WRITE) f->stop_requested = true;
    }
    note_output_commit_pitch(&f->notes, &candidate);
}

static void gate(void *context)
{
    fixture_t *f = context;
    note_output_action_t action = note_output_poll(&f->notes, 10000);
    if (action.gate_changed && action.gate_high) {
        commit_pitch(f, true, 10000);
    }
}

static void glide_tick(void *context)
{
    fixture_t *f = context;
    if (note_output_is_playing(&f->notes)) {
        commit_pitch(f, false, 12000);
    }
}

static const midi_loop_ops_t ops = {confirm, stop, receive, gate, glide_tick};

static void init(fixture_t *f, midi_input_source_t source)
{
    *f = (fixture_t){0};
    f->source.source = source;
    f->settings.midi_input = source;
    ui_init(&f->ui);
    midi_control_init(&f->control);
    const pitch_cv_config_t pitch = {36, 2.0f, 0.0f, 5.0f};
    note_playback_init(&f->notes, &pitch);
    f->control.bend = 16000;
    note_playback_on(&f->notes, 60, NOTE_OUTPUT_RETRIGGER, 1000, 0);
    note_output_select_pitch(&f->notes, 60, false, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT,
                 GLIDE_CURVE_LINEAR, f->control.bend, 0);
    note_playback_on(&f->notes, 72, NOTE_OUTPUT_RETRIGGER, 1000, 100);
    note_output_select_pitch(&f->notes, 72, true, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT,
                 GLIDE_CURVE_LINEAR, f->control.bend, 100);
    f->dac_code = f->notes.glide.last_code;
    assert(f->notes.pending && f->notes.glide.moving);
}

int main(void)
{
    fixture_t f;
    init(&f, MIDI_INPUT_TRS);
    ui_step(&f.ui, (ui_event_t){.enter = true}, &f.settings);
    ui_step(&f.ui, (ui_event_t){.rotation = 1}, &f.settings);
    ui_step(&f.ui, (ui_event_t){.enter = true}, &f.settings);
    f.input = (ui_event_t){.enter = true, .rotation = 1};
    f.old_trs_note_on = true;
    midi_loop_run(&ops, &f);
    assert(f.settings.midi_input == MIDI_INPUT_USB && f.source.source == MIDI_INPUT_USB);
    assert(!f.input.enter && f.input.rotation == 0 && f.ui.screen == UI_MENU);
    assert(f.stops == 1 && f.received == 0 && f.gate_rises == 0 && f.glide_writes == 0);

    assert(!note_manager_has_active_notes() && !f.notes.pending);

    for (loss_at_t at = BEFORE_RECEIVE; at <= DURING_GLIDE; ++at) {
        init(&f, MIDI_INPUT_USB);
        uint16_t held = f.notes.glide.last_code;
        uint64_t update_due = f.notes.glide.next_update_us;
        f.loss_at = at;
        f.stop_requested = at == BEFORE_RECEIVE;
        midi_loop_run(&ops, &f);
        assert(f.received == (unsigned)(at > DURING_RECEIVE));
        assert(f.gate_rises == (unsigned)(at == DURING_GLIDE));
        assert(f.glide_writes == (unsigned)(at == DURING_GLIDE));
        assert(f.pitch_candidate_changed == (at >= DURING_GATE));
        assert(f.stops == 1 && !f.notes.gate_high && !f.notes.pending);
        assert(f.control.bend == 8192);
        if (at == DURING_GLIDE) {
            /* Gate期限で反映した値を保持し、次のGlide候補で上書きしない。 */
            assert(f.pitch_at_gate_rise > held && f.notes.glide.last_code == f.pitch_at_gate_rise);
            assert(f.notes.glide.next_update_us == 11000);
        } else {
            assert(f.notes.glide.last_code == held && f.notes.glide.next_update_us == update_due);
        }
        assert(f.dac_code == f.notes.glide.last_code);
        assert(f.notes.glide.stopped_voltage == pitch_cv_dac_code_to_voltage(f.notes.glide.last_code));
    }

    /* IRQ復帰直後の停止通知でも、出力済みの候補は採用してから停止する。 */
    init(&f, MIDI_INPUT_USB);
    uint16_t before_gate = f.dac_code;
    f.loss_at = AFTER_GATE_WRITE;
    midi_loop_run(&ops, &f);
    assert(f.gate_rises == 1 && f.glide_writes == 1 && f.stops == 1);
    assert(f.pitch_at_gate_rise == f.dac_code && f.dac_code > before_gate);
    assert(f.notes.glide.last_code == f.dac_code && f.notes.glide.next_update_us == 11000);
    assert(f.notes.glide.stopped_voltage == pitch_cv_dac_code_to_voltage(f.dac_code));
    assert(!note_output_is_playing(&f.notes) && !f.notes.gate_high && !f.notes.pending);

    init(&f, MIDI_INPUT_TRS);
    f.loss_at = DURING_GATE;
    midi_loop_run(&ops, &f);
    assert(f.received == 1 && f.gate_rises == 1 && f.glide_writes == 2 && f.stops == 0);
    return 0;
}
