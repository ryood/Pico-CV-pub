/* RAM/UI設定の検証・適用とChannel選別、Assign値と表示用CC1の保持を行う。 */
#include "midi_control.h"
#include "note_playback.h"

#define ASSIGN_Q16_ONE 65536u

static void reset_assign(midi_control_t *state)
{
    state->assign_value = 0;
    state->assign_valid = 0;
    state->assign_filtered_q16 = 0;
}

void midi_control_init(midi_control_t *state)
{
    *state = (midi_control_t){.settings = {2, 1, ASSIGN_CC1, 1},
                              .bend = 8192, .port_bend = {8192, 8192}};
}

midi_control_settings_t midi_control_validate(midi_control_settings_t requested)
{
    if (requested.bend_range != 1 && requested.bend_range != 2 &&
        requested.bend_range != 5 && requested.bend_range != 7 &&
        requested.bend_range != 12) requested.bend_range = 2;
    if (requested.channel < 1 || requested.channel > 16) requested.channel = 1;
    if (requested.assign_source > ASSIGN_OFF) requested.assign_source = ASSIGN_CC1;
    if (requested.assign_cc > 119) requested.assign_cc = 1;
    return requested;
}

note_output_action_t midi_control_panic(midi_control_t *state,
    note_output_t *notes)
{
    reset_assign(state);
    return note_playback_clear(notes, state->bend);
}

static void center_bend_at_held_pitch(midi_control_t *state, note_output_t *notes)
{
    note_output_center_stopped_pitch(notes);
    state->bend = 8192;
    state->port_bend[0] = state->port_bend[1] = 8192;
    state->port_mod[0] = state->port_mod[1] = 0;
    state->mod_value = 0;
}

note_output_action_t midi_control_stop_input(midi_control_t *state,
    note_output_t *notes)
{
    note_output_action_t action = midi_control_panic(state, notes);
    /* Bend中央化でPitch CVが変わらないよう、停止基準をDAC保持値へ置く。 */
    center_bend_at_held_pitch(state, notes);
    return action;
}

bool midi_control_all_sound_off(midi_control_t *state, const midi_event_t *event,
    note_output_t *notes, note_output_action_t *action)
{
    if (event->type != MIDI_EVENT_CONTROL_CHANGE || event->data1 != 120 ||
        event->channel > 15 || event->channel + 1u != state->settings.channel) {
        return false;
    }
    *action = midi_control_panic(state, notes);
    return true;
}

midi_control_action_t midi_control_apply(midi_control_t *state,
    midi_control_settings_t requested, note_output_t *notes,
    uint64_t now_us)
{
    midi_control_action_t out = {0};
    requested = midi_control_validate(requested);

    bool channel_changed = requested.channel != state->settings.channel;
    if (channel_changed) {
        out.note = note_playback_clear(notes, state->bend);
        /* 通常Offとは異なり、保持DACを中央Bendの基準へ置き換える。 */
        center_bend_at_held_pitch(state, notes);
    }
    note_output_set_bend_range(notes, (float)requested.bend_range);
    if (!channel_changed && requested.bend_range != state->settings.bend_range) {
        out.pitch = note_output_update_pitch(notes, state->bend, now_us, true);
    }
    if (channel_changed || requested.assign_source != state->settings.assign_source ||
        requested.assign_cc != state->settings.assign_cc) {
        reset_assign(state);
    }
    state->settings = requested;
    return out;
}

bool midi_control_receive(midi_control_t *state, const midi_event_t *event)
{
    if (midi_event_is_realtime(event->type)) return false;
    if (event->channel > 15 || event->channel + 1u != state->settings.channel) {
        return false;
    }
    if (event->type == MIDI_EVENT_PITCH_BEND) {
        state->bend = event->value14 > 16383 ? 16383 : event->value14;
    }
    if (event->type == MIDI_EVENT_NOTE_ON && event->data2 > 0 &&
        event->data1 <= 127 && event->data2 <= 127 &&
        state->settings.assign_source == ASSIGN_VELOCITY) {
        state->assign_value = event->data2;
    }
    uint32_t cc = state->settings.assign_source == ASSIGN_CC1 ?
        1 : state->settings.assign_cc;
    if (event->type == MIDI_EVENT_CONTROL_CHANGE && event->data2 <= 127) {
        if (event->data1 == 1) state->mod_value = event->data2;
        if (event->data1 == cc && (state->settings.assign_source == ASSIGN_CC1 ||
                                  state->settings.assign_source == ASSIGN_CC)) {
            state->assign_value = event->data2;
        }
    }
    return true;
}

bool midi_control_receive_from(midi_control_t *state, midi_input_source_t origin,
                               const midi_event_t *event)
{
    if (!midi_input_is_port(origin)) return false;
    uint16_t bend = state->bend;
    if (!midi_control_receive(state, event)) return false;
    if (event->type == MIDI_EVENT_PITCH_BEND) {
        state->port_bend[origin] = state->bend;
        state->bend = bend;
    }
    uint32_t source = state->settings.assign_source;
    bool cc = event->type == MIDI_EVENT_CONTROL_CHANGE && event->data2 <= 127u;
    if (cc && event->data1 == 1u) {
        state->port_mod[origin] = event->data2;
        state->mod_origin = origin;
    }
    bool assign = (cc && ((source == ASSIGN_CC1 && event->data1 == 1u) ||
                         (source == ASSIGN_CC && event->data1 == state->settings.assign_cc))) ||
                  (source == ASSIGN_VELOCITY && event->type == MIDI_EVENT_NOTE_ON &&
                   event->data1 <= 127u && event->data2 > 0u && event->data2 <= 127u);
    if (assign) {
        state->port_assign[origin] = event->data2;
        state->assign_valid |= (uint8_t)(1u << (unsigned)origin);
        state->assign_origin = origin;
    }
    return true;
}

void midi_control_release_source(midi_control_t *state, midi_input_source_t origin)
{
    if (!midi_input_is_port(origin)) return;
    unsigned other = (unsigned)origin ^ 1u;
    state->port_bend[origin] = 8192;
    state->port_assign[origin] = 0;
    state->port_mod[origin] = 0;
    state->assign_valid &= (uint8_t)~(1u << (unsigned)origin);
    if (state->assign_origin == origin) {
        state->assign_origin = (midi_input_source_t)other;
        state->assign_value = state->assign_valid ? state->port_assign[other] : 0;
    }
    if (state->mod_origin == origin) {
        state->mod_origin = (midi_input_source_t)other;
        state->mod_value = state->port_mod[other];
    }
}

uint16_t midi_control_assign_code(uint32_t value)
{
    if (value > 127) value = 127;
    return (uint16_t)((value * 4095u + 63u) / 127u);
}

static bool assign_iir_active(const midi_control_t *state)
{
    return state->settings.assign_source == ASSIGN_CC1 &&
        state->assign_iir_mode != ASSIGN_IIR_OFF;
}

void midi_control_assign_set_iir(midi_control_t *state, uint32_t mode)
{
    if (mode > ASSIGN_IIR_100_MS) mode = ASSIGN_IIR_OFF;
    if (mode == state->assign_iir_mode) return;
    if (!assign_iir_active(state)) {
        state->assign_filtered_q16 = midi_control_assign_code(state->assign_value) * ASSIGN_Q16_ONE;
    }
    state->assign_iir_mode = mode;
}

void midi_control_assign_tick(midi_control_t *state)
{
    if (!assign_iir_active(state)) return;
    uint32_t current = state->assign_filtered_q16;
    uint32_t target = midi_control_assign_code(state->assign_value) * ASSIGN_Q16_ONE;
    bool rising = target >= current;
    uint32_t distance = rising ? target - current : current - target;
    /* 1 - exp(-1 ms / 時定数) のQ16値。距離の絶対値に同じ係数を使う。 */
    static const uint32_t coefficients[] = {
        [ASSIGN_IIR_10_MS] = 6237u,
        [ASSIGN_IIR_20_MS] = 3196u,
        [ASSIGN_IIR_30_MS] = 2149u,
        [ASSIGN_IIR_50_MS] = 1298u,
        [ASSIGN_IIR_100_MS] = 652u,
    };
    uint32_t alpha = coefficients[state->assign_iir_mode];
    uint32_t step = (uint32_t)(((uint64_t)distance * alpha + ASSIGN_Q16_ONE / 2u) / ASSIGN_Q16_ONE);
    /* 量子化で更新量が0になったら目標へ到達させる。 */
    state->assign_filtered_q16 = step == 0 ? target : rising ? current + step : current - step;
}

uint16_t midi_control_assign_output(const midi_control_t *state)
{
    if (!assign_iir_active(state)) return midi_control_assign_code(state->assign_value);
    return (uint16_t)((state->assign_filtered_q16 + ASSIGN_Q16_ONE / 2u) / ASSIGN_Q16_ONE);
}

uint16_t midi_control_assign_with_accent(const midi_control_t *state, accent_mode_t mode,
                                       unsigned level, bool playing, bool accent)
{
    uint32_t base = midi_control_assign_output(state);
    if (!playing || mode == ACCENT_OFF || level == 0 || state->settings.assign_source == ASSIGN_OFF)
        return (uint16_t)base;
    if (level > ACCENT_LEVEL_MAX) level = ACCENT_LEVEL_MAX;
    uint32_t full = midi_control_assign_code(127u);
    uint32_t gain = (full * level + ACCENT_LEVEL_MAX / 2u) / ACCENT_LEVEL_MAX;
    /* 先に変調幅を量子化し、SCALEDではDACコード上でも音符間の差を固定する。 */
    if (mode == ACCENT_SCALED) base = (base * (full - gain) + full / 2u) / full;
    uint32_t code = base + (accent ? gain : 0u);
    return (uint16_t)(code > full ? full : code);
}
