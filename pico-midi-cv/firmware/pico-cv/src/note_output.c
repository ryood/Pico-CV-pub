/* 選択済みノートのGate、Pitch CV、Glideの再生状態を管理する。 */
#include "note_output.h"

static note_output_action_t empty_action(void)
{
    note_output_action_t action = {0};
    return action;
}

static void set_gate(note_output_t *state, note_output_action_t *action,
                     bool high)
{
    action->gate_changed = state->gate_high != high;
    action->gate_high = high;
    state->gate_high = high;
}

void note_output_init(note_output_t *state, const pitch_cv_config_t *config)
{
    state->gate_high = false;
    state->pending = false;
    state->deadline_us = 0;
    glide_init(&state->glide, config);
}

note_output_action_t note_output_select(note_output_t *state, uint8_t note,
    bool pitch_changed, bool retrigger, uint32_t low_us, uint64_t now_us)
{
    note_output_action_t action = empty_action();
    if (note > 127u || (!state->gate_high && !state->pending && !pitch_changed)) {
        return action;
    }
    action.pitch_changed = pitch_changed;
    action.note = note;

    if (state->pending) {
        /* Low中の選音や再発音要求で、確定済みの期限を変えない。 */
        return action;
    }
    if (!state->gate_high) {
        set_gate(state, &action, true);
    } else if (retrigger) {
        if (low_us < NOTE_OUTPUT_LOW_MIN_US) {
            low_us = NOTE_OUTPUT_LOW_MIN_US;
        } else if (low_us > NOTE_OUTPUT_LOW_MAX_US) {
            low_us = NOTE_OUTPUT_LOW_MAX_US;
        }
        state->pending = true;
        state->deadline_us = now_us + low_us;
        set_gate(state, &action, false);
    }
    return action;
}

static note_output_action_t release_gate(note_output_t *state)
{
    note_output_action_t action = empty_action();
    state->pending = false;
    set_gate(state, &action, false);
    return action;
}

note_output_action_t note_output_stop(note_output_t *state, uint16_t bend)
{
    glide_stop(&state->glide, bend);
    return release_gate(state);
}

note_output_action_t note_output_end_pulse(note_output_t *state, uint16_t bend)
{
    /* 補間がなければ従来のPitch保持を使う。 */
    return state->glide.moving ? release_gate(state) : note_output_stop(state, bend);
}

note_output_action_t note_output_poll(note_output_t *state, uint64_t now_us)
{
    note_output_action_t action = empty_action();
    if (state->pending && now_us >= state->deadline_us) {
        state->pending = false;
        set_gate(state, &action, true);
    }
    return action;
}

glide_output_t note_output_select_pitch(note_output_t *state, uint8_t note,
    bool overlap, uint32_t mode, uint32_t time_ms, uint32_t rate_mode,
    uint32_t curve, uint16_t bend, uint64_t now_us)
{
    return glide_select(&state->glide, note, overlap, mode, time_ms, rate_mode,
                        curve, bend, now_us);
}

glide_output_t note_output_select_arp_pitch(note_output_t *state, uint8_t note,
    uint32_t mode, uint32_t time_ms, uint32_t rate_mode, uint32_t curve,
    uint16_t bend, uint64_t now_us)
{
    glide_t *glide = &state->glide;
    if (mode == GLIDE_ALWAYS && time_ms != 0 && glide->has_note && glide->last_note == note) {
        if (glide->active) return glide_update(glide, bend, now_us, true);

        /* 完了後の再発音では、DACの量子化差だけで補間を再開しない。 */
        float voltage = pitch_cv_limit_voltage(&glide->config,
            glide->target_voltage + pitch_cv_bend_voltage(&glide->config, bend));
        if (pitch_cv_voltage_to_dac_code(voltage) == glide->last_code) mode = GLIDE_OFF;
    }
    return note_output_select_pitch(state, note, false, mode, time_ms, rate_mode,
                                    curve, bend, now_us);
}

glide_output_t note_output_update_pitch(note_output_t *state, uint16_t bend,
    uint64_t now_us, bool force)
{
    return glide_update(&state->glide, bend, now_us, force);
}

glide_output_t note_output_prepare_pitch(const note_output_t *state, glide_t *candidate,
    uint16_t bend, uint64_t now_us, bool force)
{
    *candidate = state->glide;
    return glide_update(candidate, bend, now_us, force);
}

void note_output_commit_pitch(note_output_t *state, const glide_t *candidate)
{
    state->glide = *candidate;
}

void note_output_center_stopped_pitch(note_output_t *state)
{
    if (state->glide.has_note && !state->glide.active) {
        state->glide.stopped_voltage = pitch_cv_dac_code_to_voltage(state->glide.last_code);
    }
}

void note_output_set_bend_range(note_output_t *state, float semitones)
{
    state->glide.config.bend_range_semitones = semitones;
}
