/* 物理押鍵から選音と1ステップ分のGate期限を生成する。 */
#include "arp.h"
#include "note_manager.h"
#include "note_playback.h"
#include <string.h>

#define MINUTE_US UINT32_C(60000000)
#define POT_MAX 4095u
#define POT_SCALE 256u
#define CLOCK_PPQN 24u
#define CLOCK_INITIAL_US (MINUTE_US / (120u * CLOCK_PPQN))
#define CLOCK_MIN_SAMPLE_US 2000u
#define CLOCK_MAX_SAMPLE_US 125000u
#define CLOCK_TIMEOUT_MIN_US 250000u
#define CLOCK_TIMEOUT_TICKS 6u
#define CLOCK_FILTER_DIVISOR 4
#define ARP_RANDOM_SEED UINT32_C(0x6d2b79f5)

void arp_init(arp_t *arp)
{
    *arp = (arp_t){.bpm = ARP_DEFAULT_BPM, .rate = ARP_RATE_EIGHTH, .octaves = 1,
                   .gate_length = ARP_GATE_LENGTH_DEFAULT, .random_state = ARP_RANDOM_SEED};
}

void arp_set_bpm(arp_t *arp, unsigned bpm)
{
    if (bpm < ARP_MIN_BPM) bpm = ARP_MIN_BPM;
    if (bpm > ARP_MAX_BPM) bpm = ARP_MAX_BPM;
    arp->bpm = (uint16_t)bpm;
}

void arp_set_rate(arp_t *arp, arp_rate_t rate)
{
    if ((unsigned)rate < ARP_RATE_COUNT) arp->rate = rate;
}

void arp_set_gate_length(arp_t *arp, unsigned percent)
{
    if (percent >= ARP_GATE_LENGTH_STEP && percent <= ARP_GATE_LENGTH_MAX &&
        percent % ARP_GATE_LENGTH_STEP == 0u) arp->gate_length = (uint8_t)percent;
}

static uint8_t steps_per_beat(arp_rate_t rate)
{
    static const uint8_t counts[ARP_RATE_COUNT] = {1, 2, 3, 4, 6, 8};
    return counts[rate];
}

static uint16_t requested_divisor(const arp_t *arp)
{
    return (uint16_t)(arp->bpm * steps_per_beat(arp->rate));
}

static uint32_t step_period(const arp_t *arp, uint16_t divisor)
{
    uint32_t remainder = divisor == arp->clock_divisor ? arp->clock_remainder : 0u;
    return (MINUTE_US + remainder) / divisor;
}

static void advance_grid(arp_t *arp, uint64_t grid_us, uint16_t divisor, uint32_t period)
{
    /* 同一周期の端数を次の期限に繰り越し、拍の累積誤差を抑える。 */
    uint32_t remainder = divisor == arp->clock_divisor ? arp->clock_remainder : 0u;
    arp->clock_remainder = (uint16_t)(MINUTE_US + remainder - period * divisor);
    arp->clock_divisor = divisor;
    arp->step_us = grid_us + period;
}

static uint64_t latest_grid(arp_t *arp, uint64_t now_us, uint64_t *skipped)
{
    uint64_t late = now_us - arp->step_us;
    uint16_t divisor = arp->clock_divisor;
    if (late < step_period(arp, divisor)) return arp->step_us;

    /* 1分で端数が一巡するため、長い遅延も残り1分未満の範囲だけ計算する。 */
    uint32_t partial = (uint32_t)(late % MINUTE_US);
    uint64_t steps = (((uint64_t)partial + 1u) * divisor - 1u - arp->clock_remainder) /
                     MINUTE_US;
    *skipped = (late / MINUTE_US) * divisor + steps;
    uint64_t ticks = steps * MINUTE_US + arp->clock_remainder;
    arp->clock_remainder = (uint16_t)(ticks % divisor);
    return now_us - partial + ticks / divisor;
}

void arp_set_pattern(arp_t *arp, arp_pattern_t pattern)
{
    if ((unsigned)pattern >= ARP_PATTERN_COUNT || pattern == arp->pattern) return;
    arp->pattern = pattern;
    arp->pattern_restart = true;
}

void arp_set_octaves(arp_t *arp, unsigned octaves)
{
    if (octaves >= 1 && octaves <= ARP_MAX_OCTAVES) arp->octaves = (uint8_t)octaves;
}

void arp_set_rhythm(arp_t *arp, rhythm_id_t rhythm)
{
    if ((unsigned)rhythm >= RHYTHM_COUNT || rhythm == arp->rhythm) return;
    arp->rhythm = rhythm;
    arp->accent = false;
    if (arp->clock_source == ARP_CLOCK_EXTERNAL && arp->slide_link && !arp->full_gate)
        arp->gate_off_us = arp->external.nominal_gate_off_us;
    arp->slide_link = false;
    arp->rhythm_position = 0;
}

void arp_set_mode(arp_t *arp, arp_mode_t mode)
{
    if ((unsigned)mode >= ARP_MODE_COUNT || mode == arp->mode) return;
    arp->reevaluate |= arp->mode == ARP_MODE_DIATONIC || mode == ARP_MODE_DIATONIC;
    arp->mode = mode;
    arp->pattern_restart = true;
}

void arp_set_chord(arp_t *arp, arp_chord_t chord)
{
    if ((unsigned)chord >= ARP_CHORD_COUNT || chord == arp->chord) return;
    arp->chord = chord;
    if (arp->mode == ARP_MODE_CHORD) arp->pattern_restart = true;
}

void arp_set_diatonic(arp_t *arp, arp_diatonic_t settings)
{
    if (settings.key >= ARP_KEY_COUNT || (unsigned)settings.scale >= ARP_SCALE_COUNT ||
        (unsigned)settings.voicing >= ARP_VOICING_COUNT ||
        (unsigned)settings.outside >= ARP_OOS_COUNT) return;
    if (arp->mode == ARP_MODE_DIATONIC &&
        (settings.key != arp->diatonic.key || settings.scale != arp->diatonic.scale ||
         settings.voicing != arp->diatonic.voicing || settings.outside != arp->diatonic.outside)) {
        arp->reevaluate = true;
    }
    arp->diatonic = settings;
}

typedef struct {
    uint8_t notes[4];
    const uint8_t *raw_notes;
    size_t count;
    bool generated;
    uint8_t root_press;
} note_source_t;

static void build_chord(note_source_t *source, uint8_t root, arp_chord_t type)
{
    static const struct { uint8_t count, offsets[4]; } definitions[ARP_CHORD_COUNT] = {
        [ARP_CHORD_MAJOR] = {3, {0, 4, 7}}, [ARP_CHORD_MINOR] = {3, {0, 3, 7}},
        [ARP_CHORD_DIM] = {3, {0, 3, 6}},   [ARP_CHORD_AUG] = {3, {0, 4, 8}},
        [ARP_CHORD_SUS2] = {3, {0, 2, 7}},  [ARP_CHORD_SUS4] = {3, {0, 5, 7}},
        [ARP_CHORD_7TH] = {4, {0, 4, 7, 10}}, [ARP_CHORD_MAJ7] = {4, {0, 4, 7, 11}},
        [ARP_CHORD_MIN7] = {4, {0, 3, 7, 10}}, [ARP_CHORD_MAJ6] = {4, {0, 4, 7, 9}},
        [ARP_CHORD_MIN6] = {4, {0, 3, 7, 9}}, [ARP_CHORD_POWER] = {2, {0, 7}},
    };
    for (size_t i = 0; i < definitions[type].count; ++i) {
        unsigned note = (unsigned)root + definitions[type].offsets[i];
        if (note <= 127u) source->notes[source->count++] = (uint8_t)note;
    }
}

enum { SCALE_DEGREES = 7 };

static unsigned scale_degree(const uint8_t *scale, int note, unsigned key)
{
    unsigned pc = ((unsigned)note + 12u - key) % 12u;
    unsigned degree = 0;
    while (degree < SCALE_DEGREES && scale[degree] != pc) ++degree;
    return degree;
}

static void build_diatonic(note_source_t *source, arp_diatonic_t settings,
                           const uint8_t *notes, size_t count)
{
    static const uint8_t scales[ARP_SCALE_COUNT][SCALE_DEGREES] = {
        [ARP_SCALE_MAJOR] = {0, 2, 4, 5, 7, 9, 11},
        [ARP_SCALE_NATURAL_MINOR] = {0, 2, 3, 5, 7, 8, 10},
    };
    const uint8_t *scale = scales[settings.scale];
    /* 元の押鍵順を維持し、新しい順に有効なルートを探す。 */
    for (size_t i = count; i > 0; --i) {
        int root = notes[i - 1u];
        unsigned degree = scale_degree(scale, root, settings.key);
        int direction = settings.outside == ARP_OOS_DOWN ? -1 : 1;
        while (degree == SCALE_DEGREES && settings.outside != ARP_OOS_IGNORE) {
            root += direction;
            if (root < 0 || root > 127) break;
            degree = scale_degree(scale, root, settings.key);
        }
        if (degree == SCALE_DEGREES) continue;

        source->root_press = notes[i - 1u];
        unsigned tone_count = settings.voicing == ARP_VOICING_SEVENTH ? 4u : 3u;
        for (unsigned tone_index = 0; tone_index < tone_count; ++tone_index) {
            unsigned index = degree + 2u * tone_index;
            unsigned tone = (unsigned)root + scale[index % SCALE_DEGREES] +
                            12u * (index / SCALE_DEGREES) - scale[degree];
            if (tone <= 127u) source->notes[source->count++] = (uint8_t)tone;
        }
        return;
    }
}

static note_source_t current_source(const arp_t *arp)
{
    const uint8_t *notes = arp->hold ? arp->held_notes : note_manager_active_notes();
    size_t count = arp->hold ? arp->held_count : note_manager_active_count();
    note_source_t source = {.generated = arp->mode != ARP_MODE_NORMAL};
    if (arp->mode == ARP_MODE_DIATONIC) {
        build_diatonic(&source, arp->diatonic, notes, count);
    } else if (source.generated) {
        if (count) {
            source.root_press = notes[count - 1u];
            build_chord(&source, source.root_press, arp->chord);
        }
    } else {
        source.raw_notes = notes;
        source.count = count;
    }
    return source;
}

static const uint8_t *source_notes(const note_source_t *source)
{
    return source->generated ? source->notes : source->raw_notes;
}

static uint8_t source_note_at(const note_source_t *source, size_t index)
{
    return source_notes(source)[index];
}

static size_t source_index_of(const note_source_t *source, uint8_t note)
{
    const uint8_t *notes = source_notes(source);
    size_t index = 0;
    while (index < source->count && notes[index] != note) ++index;
    return index;
}

static uint8_t next_pitch(const note_source_t *source, uint8_t after, bool descending, bool *wrapped)
{
    uint8_t note = 0;
    note_list_next_pitch(source_notes(source), source->count, after, descending, &note, wrapped);
    return note;
}

static bool restart_selection(arp_t *arp, const note_source_t *source)
{
    bool restart = arp->pattern_restart;
    if (arp->mode == ARP_MODE_DIATONIC) {
        restart |= source->count != arp->previous_tone_count ||
                   memcmp(source->notes, arp->previous_tones, source->count) != 0;
        memcpy(arp->previous_tones, source->notes, source->count);
        arp->previous_tone_count = source->count;
    } else if (source->generated) {
        uint8_t root = source->notes[0];
        restart |= root != arp->chord_root;
        arp->chord_root = root;
    }
    arp->pattern_restart = false;
    if (restart) arp->descending = arp->pattern == ARP_PATTERN_DOWN;

    return restart;
}

static size_t selection_index(const note_source_t *source, const uint8_t *expanded,
                              size_t count, uint8_t note)
{
    if (!expanded) return source_index_of(source, note);
    size_t index = 0;
    while (index < count && expanded[index] != note) ++index;
    return index;
}

static uint8_t select_note(arp_t *arp, const note_source_t *source, bool restart,
                           const uint8_t *expanded, size_t count)
{
    if (count == 1) return expanded ? expanded[0] : source_note_at(source, 0);
    if (arp->pattern == ARP_PATTERN_RANDOM) {
        uint32_t x = arp->random_state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        arp->random_state = x;
        return expanded ? expanded[x % count] : source_note_at(source, x % count);
    }
    if (arp->pattern == ARP_PATTERN_AS_PLAYED) {
        size_t last = selection_index(source, expanded, count, arp->last_note);
        /* 前回音が離鍵済みなら、現時点で最古の押鍵へ戻る。 */
        size_t next = restart || last + 1 >= count ? 0 : last + 1;
        return expanded ? expanded[next] : source_note_at(source, next);
    }

    bool wrapped;
    uint8_t after = restart ? (arp->descending ? 0 : 127) : arp->last_note;
    uint8_t note = 0;
    if (expanded) {
        note_list_next_pitch(expanded, count, after, arp->descending, &note, &wrapped);
    } else {
        note = next_pitch(source, after, arp->descending, &wrapped);
    }
    if (!restart && wrapped &&
        (arp->pattern == ARP_PATTERN_UP_DOWN || arp->pattern == ARP_PATTERN_UP_DOWN_2)) {
        arp->descending = !arp->descending;
        /* UP-DOWN 2でも、離鍵済みの端点は繰り返さない。 */
        if (arp->pattern == ARP_PATTERN_UP_DOWN_2 &&
            selection_index(source, expanded, count, arp->last_note) < count) return arp->last_note;
        if (expanded)
            note_list_next_pitch(expanded, count, arp->last_note, arp->descending, &note, &wrapped);
        else
            note = next_pitch(source, arp->last_note, arp->descending, &wrapped);
    }
    return note;
}

/* 展開音は最大128種類。基準音の順序を保ち、新しい音だけ電圧範囲を確認する。 */
static uint8_t select_expanded(arp_t *arp, const note_source_t *base, const pitch_cv_config_t *config)
{
    uint8_t notes[128];
    uint32_t seen[4] = {0};
    size_t count = 0;
    float max_voltage = pitch_cv_limit_voltage(config, pitch_cv_dac_code_to_voltage(UINT16_MAX));
    float min_note = config->base_note + config->min_voltage * 12.0f;
    float max_note = config->base_note + max_voltage * 12.0f;
    for (unsigned octave = 0; octave < arp->octaves; ++octave) {
        for (size_t i = 0; i < base->count; ++i) {
            unsigned note = source_note_at(base, i) + 12u * octave;
            if (note > 127u) continue;
            uint32_t mask = UINT32_C(1) << (note % 32u);
            if (seen[note / 32u] & mask) continue;
            seen[note / 32u] |= mask;
            if (octave && ((float)note < min_note || (float)note > max_note)) continue;
            notes[count++] = (uint8_t)note;
        }
    }
    bool restart = restart_selection(arp, base) || !arp->note_started;
    if (restart) arp->descending = arp->pattern == ARP_PATTERN_DOWN;
    return select_note(arp, base, restart, notes, count);
}

static void clear_pulse(arp_t *arp)
{
    arp->running = false;
    arp->reevaluate = false;
    arp->gate_off_us = 0;
    arp->accent = false;
    arp->slide_link = false;
    arp->external.gate_end_tick = 0;
    arp->external.candidate_valid = false;
    arp->external.skipped_boundary = false;
}

static void reset_playback(arp_t *arp)
{
    clear_pulse(arp);
    arp->step_us = 0;
    arp->rhythm_position = 0;
    arp->note_started = false;
    arp->external.phrase_started = false;
}

void arp_cancel(arp_t *arp)
{
    reset_playback(arp);
    arp->external = (arp_external_clock_t){0};
    arp->hold = false;
    arp->held_count = 0;
    arp->held_presses.count = 0;
}

static void capture_held_notes(arp_t *arp)
{
    arp->held_count = note_manager_active_count();
    memcpy(arp->held_notes, note_manager_active_notes(), arp->held_count);
    note_manager_snapshot(&arp->held_presses);
}

note_output_action_t arp_set_hold(arp_t *arp, note_output_t *output,
    bool enabled, uint16_t bend)
{
    if (!arp->enabled || arp->hold == enabled) return (note_output_action_t){0};
    arp->hold = enabled;
    if (enabled) {
        capture_held_notes(arp);
        return (note_output_action_t){0};
    }

    arp->held_count = 0;
    if (!current_source(arp).count) {
        reset_playback(arp);
        return note_output_stop(output, bend);
    }
    /* LOW待ちの音は最新の押鍵より古いことがあるため、次のステップから再選音する。 */
    if (output->pending) {
        arp->gate_off_us = 0;
        arp->slide_link = false;
        return note_output_end_pulse(output, bend);
    }
    return (note_output_action_t){0};
}

note_output_action_t arp_set_enabled(arp_t *arp, note_output_t *output,
    bool enabled, uint16_t bend)
{
    if (arp->enabled == enabled) return (note_output_action_t){0};
    arp_cancel(arp);
    arp->enabled = enabled;
    return note_playback_clear(output, bend);
}

static bool source_origin(const arp_t *arp, uint8_t note, midi_input_source_t *origin)
{
    return arp->hold ? note_press_origin(&arp->held_presses, note, origin) :
                       note_manager_origin(note, origin);
}

note_output_action_t arp_release_source(arp_t *arp, note_output_t *output,
    midi_input_source_t origin, uint16_t bend)
{
    size_t removed = note_manager_clear_source(origin);
    if (arp->hold && note_press_clear_source(&arp->held_presses, origin)) {
        arp->held_count = note_press_project(&arp->held_presses, arp->held_notes);
        if (!arp->held_count) arp->hold = false;
        ++removed;
    }
    bool owns_voice = arp->note_started && arp->voice_origin == origin;
    bool owns_candidate = arp->external.candidate_valid &&
        arp->external.candidate.kind == RHYTHM_NOTE && arp->external.candidate.origin == origin;
    if (!removed && !owns_voice && !owns_candidate) return (note_output_action_t){0};
    if (!current_source(arp).count) {
        reset_playback(arp);
        return note_output_stop(output, bend);
    }

    /* 消失した入力の予約を無効化する。残存する拍とリズム位置は維持する。 */
    arp_step_t *candidate = &arp->external.candidate;
    if (owns_candidate && !source_origin(arp, candidate->origin_note, &candidate->origin))
        arp->external.candidate_valid = false;
    if (!owns_voice || source_origin(arp, arp->voice_note, &arp->voice_origin))
        return (note_output_action_t){0};

    arp->gate_off_us = 0;
    arp->external.gate_end_tick = 0;
    arp->slide_link = false;
    arp->accent = false;
    return note_output_stop(output, bend);
}

static arp_step_t select_step(arp_t *arp, const note_source_t *source,
    const pitch_cv_config_t *config)
{
    const rhythm_preset_t *preset = rhythm_preset(arp->rhythm);
    unsigned position = arp->rhythm_position;
    arp->rhythm_position = (uint8_t)((position + 1u) % preset->length);
    arp_step_t step = {.kind = rhythm_step(preset, position)};
    if (step.kind != RHYTHM_NOTE) return step;

    uint8_t note = 0;
    if (arp->octaves > 1)
        note = select_expanded(arp, source, config);
    else if (!arp->note_started && !source->generated && !arp->pattern_restart)
        note = source_note_at(source, source->count - 1u);
    else
        note = select_note(arp, source, restart_selection(arp, source), NULL, source->count);
    arp->note_started = true;
    arp->last_note = note;
    step.note = note;
    step.origin_note = source->generated ? source->root_press : note;
    if (!source->generated) {
        /* オクターブ展開は低いオクターブを先に採用する。 */
        for (unsigned octave = 0; octave < arp->octaves && 12u * octave <= note; ++octave) {
            uint8_t base = (uint8_t)(note - 12u * octave);
            if (source_index_of(source, base) == source->count) continue;
            step.origin_note = base;
            break;
        }
    }
    (void)source_origin(arp, step.origin_note, &step.origin);
    step.attributes = rhythm_attributes(preset, position);
    step.length = (uint8_t)rhythm_note_length(preset, position);
    step.link_next = (rhythm_attributes(preset, position + step.length) & RHYTHM_ATTR_SLIDE) != 0;
    return step;
}

static bool connects_slide(const arp_t *arp, const note_output_t *output, arp_step_t step)
{
    return arp->slide_link && output->gate_high && (step.attributes & RHYTHM_ATTR_SLIDE);
}

static note_output_action_t output_step(arp_t *arp, note_output_t *output,
    arp_step_t step, uint16_t bend, uint64_t now_us)
{
    if (step.kind == RHYTHM_TIE) return (note_output_action_t){0};
    if (step.kind == RHYTHM_REST) {
        arp->accent = false;
        arp->slide_link = false;
        arp->gate_off_us = 0;
        if (output->gate_high || output->pending) return note_output_end_pulse(output, bend);
        return (note_output_action_t){0};
    }

    /* 持続音と新しいNOTEが重なる場合は、既存の短いRetrigger LOWを挟む。 */
    bool slide = connects_slide(arp, output, step);
    arp->voice_origin = step.origin;
    arp->voice_note = step.origin_note;
    arp->accent = (step.attributes & RHYTHM_ATTR_ACCENT) != 0;
    arp->slide_link = step.link_next;
    note_output_action_t action = note_output_select(output, step.note, true,
        output->gate_high && !slide, NOTE_OUTPUT_LOW_MIN_US, now_us);
    action.slide = slide;
    return action;
}

static note_output_action_t play_step(arp_t *arp, note_output_t *output,
    const note_source_t *source, uint16_t bend, uint16_t divisor, uint32_t period,
    uint64_t grid_us, uint64_t now_us)
{
    advance_grid(arp, grid_us, divisor, period);
    arp_step_t step = select_step(arp, source, &output->glide.config);
    if (step.kind != RHYTHM_NOTE) return output_step(arp, output, step, bend, now_us);
    bool slide = connects_slide(arp, output, step);
    bool retrigger = output->gate_high && !slide;
    arp->full_gate = arp->gate_length == ARP_GATE_LENGTH_MAX;
    if (arp->full_gate) {
        /* 100%は次の音符境界に合わせ、Retrigger LOWも音符内に収める。 */
        arp->gate_off_us = arp->step_us +
            ((uint64_t)(step.length - 1u) * MINUTE_US + arp->clock_remainder) / divisor;
    } else {
        uint64_t high_us = (uint64_t)period * step.length * arp->gate_length / 100u;
        arp->gate_off_us = now_us + (retrigger ? NOTE_OUTPUT_LOW_MIN_US : 0u) + high_us;
    }
    return output_step(arp, output, step, bend, now_us);
}

static void begin_playback(arp_t *arp, const note_source_t *source)
{
    arp->running = true;
    arp->reevaluate = false;
    arp->descending = arp->pattern == ARP_PATTERN_DOWN;
    arp->pattern_restart = source->generated;
    arp->rhythm_position = 0;
    arp->note_started = false;
    arp->accent = false;
    arp->slide_link = false;
    arp->clock_divisor = 0;
}

static note_output_action_t start_playback(arp_t *arp, note_output_t *output,
    const note_source_t *source, uint16_t bend, uint64_t now_us)
{
    begin_playback(arp, source);
    uint16_t divisor = requested_divisor(arp);
    return play_step(arp, output, source, bend, divisor, step_period(arp, divisor), now_us, now_us);
}

note_output_action_t arp_note_on(arp_t *arp, note_output_t *output,
    uint8_t note, uint64_t now_us)
{
    return arp_note_on_from(MIDI_INPUT_TRS, arp, output, note, now_us);
}

note_output_action_t arp_note_on_from(midi_input_source_t origin, arp_t *arp, note_output_t *output,
    uint8_t note, uint64_t now_us)
{
    bool first = !note_manager_has_active_notes();
    if (!note_manager_note_on_from(origin, note)) return (note_output_action_t){0};
    if (arp->hold) {
        capture_held_notes(arp);
        if (arp->running && arp->mode == ARP_MODE_DIATONIC) arp->reevaluate = true;
    }
    if (arp->clock_source == ARP_CLOCK_EXTERNAL) return (note_output_action_t){0};
    if (arp->running || arp->gate_off_us ||
        (!first && arp->mode != ARP_MODE_DIATONIC && !arp->reevaluate)) {
        return (note_output_action_t){0};
    }
    note_source_t source = current_source(arp);
    if (!source.count) return (note_output_action_t){0};
    return start_playback(arp, output, &source, 8192, now_us);
}

note_output_action_t arp_note_off(arp_t *arp, note_output_t *output,
    uint8_t note, uint16_t bend)
{
    return arp_note_off_from(MIDI_INPUT_TRS, arp, output, note, bend);
}

note_output_action_t arp_note_off_from(midi_input_source_t origin, arp_t *arp, note_output_t *output,
    uint8_t note, uint16_t bend)
{
    if (!note_manager_note_off_from(origin, note)) return (note_output_action_t){0};
    if (arp->hold) return (note_output_action_t){0};
    bool held = note_manager_has_active_notes();
    if (held && (arp->mode != ARP_MODE_DIATONIC || current_source(arp).count)) {
        return (note_output_action_t){0};
    }
    if (arp->clock_source == ARP_CLOCK_EXTERNAL) {
        reset_playback(arp);
    } else {
        arp_cancel(arp);
    }
    return note_output_stop(output, bend);
}

note_output_action_t arp_set_clock_source(arp_t *arp, note_output_t *output,
    arp_clock_source_t source, uint16_t bend)
{
    if (arp->clock_source == source) return (note_output_action_t){0};
    arp_cancel(arp);
    arp->clock_source = source;
    return note_playback_clear(output, bend);
}

static bool external_running(const arp_external_clock_t *clock)
{
    return clock->transport == ARP_EXT_RUNNING;
}

static bool external_resumable(const arp_external_clock_t *clock)
{
    return clock->transport == ARP_EXT_STOPPED || clock->transport == ARP_EXT_LOST;
}

static note_output_action_t suspend_external(arp_t *arp, note_output_t *output,
    uint16_t bend, arp_external_status_t reason)
{
    if (!arp->enabled || arp->clock_source != ARP_CLOCK_EXTERNAL ||
        !external_running(&arp->external))
        return (note_output_action_t){0};
    if (reason == ARP_EXT_LOST && arp->external.master_valid)
        return arp_external_port_lost(arp, output, arp->external.master, bend);
    clear_pulse(arp);
    arp->external.transport = reason;
    return note_output_stop(output, bend);
}

note_output_action_t arp_stop_external(arp_t *arp, note_output_t *output, uint16_t bend)
{
    return suspend_external(arp, output, bend, ARP_EXT_STOPPED);
}

arp_external_status_t arp_external_status(const arp_t *arp)
{
    const arp_external_clock_t *clock = &arp->external;
    if (clock->master_lost) return ARP_EXT_LOST;
    if (external_resumable(clock)) return clock->transport;
    if (external_running(clock)) return clock->ticks ? ARP_EXT_RUNNING : ARP_EXT_WAIT_CLOCK;
    return clock->seen_clock ? ARP_EXT_WAIT_START : ARP_EXT_WAIT_CLOCK;
}

static uint32_t clock_interval(const arp_external_clock_t *clock)
{
    return clock->interval_us ? clock->interval_us : CLOCK_INITIAL_US;
}

bool arp_external_bpm(const arp_t *arp, unsigned *bpm)
{
    uint32_t beat_us = arp->external.interval_us * CLOCK_PPQN;
    if (!beat_us || !bpm) return false;
    *bpm = (MINUTE_US + beat_us / 2u) / beat_us;
    return true;
}

static bool clock_timed_out(const arp_external_clock_t *clock, uint64_t now_us)
{
    uint32_t timeout = clock_interval(clock) * CLOCK_TIMEOUT_TICKS;
    if (timeout < CLOCK_TIMEOUT_MIN_US) timeout = CLOCK_TIMEOUT_MIN_US;
    return (external_running(clock) || clock->seen_clock) &&
        now_us - clock->last_clock_us >= timeout;
}

bool arp_route_realtime(arp_t *arp, midi_input_source_t origin,
                        midi_event_type_t type, uint64_t now_us)
{
    if (!arp->enabled || arp->clock_source != ARP_CLOCK_EXTERNAL || !midi_input_is_port(origin))
        return false;
    arp_external_clock_t *clock = &arp->external;
    if (type == MIDI_EVENT_START) {
        if (clock->master_valid && clock->master != origin && external_running(clock) &&
            !clock_timed_out(clock, now_us)) return false;
        if (!clock->master_valid || clock->master != origin || clock_timed_out(clock, now_us))
            *clock = (arp_external_clock_t){0};
        clock->master = origin;
        clock->master_valid = true;
        return true;
    }
    if (!clock->master_valid || clock->master != origin) return false;
    if (type == MIDI_EVENT_STOP && external_running(clock) && clock_timed_out(clock, now_us))
        return false;
    return type == MIDI_EVENT_CLOCK || type == MIDI_EVENT_STOP ||
           (type == MIDI_EVENT_CONTINUE && clock->transport == ARP_EXT_STOPPED);
}

note_output_action_t arp_external_port_lost(arp_t *arp, note_output_t *output,
    midi_input_source_t origin, uint16_t bend)
{
    if (!arp->external.master_valid || arp->external.master != origin)
        return (note_output_action_t){0};
    reset_playback(arp);
    arp->external = (arp_external_clock_t){.master_lost = true};
    return note_output_stop(output, bend);
}

static void forget_clock_samples(arp_external_clock_t *clock)
{
    clock->seen_clock = false;
    clock->interval_us = 0;
    clock->sample_clocks = 0;
}

note_output_action_t arp_start_external(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us)
{
    if (!arp->enabled || arp->clock_source != ARP_CLOCK_EXTERNAL)
        return (note_output_action_t){0};
    arp_external_clock_t *clock = &arp->external;
    if (clock_timed_out(clock, now_us)) forget_clock_samples(clock);
    reset_playback(arp);
    arp->random_state = ARP_RANDOM_SEED;
    clock->transport = ARP_EXT_RUNNING;
    clock->clocks_until_step = 1;
    clock->ticks = 0;
    clock->last_clock_us = now_us;
    return note_output_stop(output, bend);
}

void arp_continue_external(arp_t *arp, uint64_t now_us)
{
    arp_external_clock_t *clock = &arp->external;
    if (!arp->enabled || arp->clock_source != ARP_CLOCK_EXTERNAL || !external_resumable(clock))
        return;
    if (clock_timed_out(clock, now_us)) forget_clock_samples(clock);
    clock->transport = ARP_EXT_RUNNING;
    clock->last_clock_us = now_us;
}

static void observe_clock(arp_external_clock_t *clock, uint64_t now_us)
{
    clock->last_clock_us = now_us;
    if (!clock->seen_clock) {
        clock->seen_clock = true;
        clock->sample_us = now_us;
        return;
    }
    ++clock->sample_clocks;
    uint64_t elapsed = now_us - clock->sample_us;
    /* 同じポーリングで詰まった間隔は保留し、次の観測までのClock数で割る。 */
    if (elapsed < CLOCK_MIN_SAMPLE_US) return;
    uint64_t interval = elapsed / clock->sample_clocks;
    clock->sample_us = now_us;
    clock->sample_clocks = 0;
    if (interval < CLOCK_MIN_SAMPLE_US || interval > CLOCK_MAX_SAMPLE_US) return;
    if (!clock->interval_us) clock->interval_us = (uint32_t)interval;
    else {
        int32_t delta = (int32_t)interval - (int32_t)clock->interval_us;
        clock->interval_us = (uint32_t)((int32_t)clock->interval_us + delta / CLOCK_FILTER_DIVISOR);
    }
}

note_output_action_t arp_receive_clock(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us)
{
    note_output_action_t action = {0};
    if (!arp->enabled || arp->clock_source != ARP_CLOCK_EXTERNAL) return action;
    arp_external_clock_t *clock = &arp->external;
    if (clock_timed_out(clock, now_us)) {
        action = suspend_external(arp, output, bend, ARP_EXT_LOST);
        forget_clock_samples(clock);
        if (clock->master_lost) return action;
    }
    observe_clock(clock, now_us);
    if (!external_running(clock)) return action;

    ++clock->ticks;
    if (--clock->clocks_until_step != 0) return action;
    clock->step_clocks = (uint8_t)(CLOCK_PPQN / steps_per_beat(arp->rate));
    clock->clocks_until_step = clock->step_clocks;
    note_source_t source = current_source(arp);
    if (!source.count) return action;
    if (!clock->phrase_started) {
        begin_playback(arp, &source);
        clock->phrase_started = true;
    }
    arp->running = true;
    /* 境界時点の選音を確定し、同じ受信回では最後の境界だけを出力する。 */
    clock->skipped_boundary |= clock->candidate_valid;
    clock->candidate = select_step(arp, &source, &output->glide.config);
    clock->candidate_valid = true;
    clock->boundary_us = now_us;
    clock->boundary_tick = clock->ticks;
    clock->step_interval_us = clock_interval(clock);
    return action;
}

static bool external_gate_due(const arp_t *arp, uint64_t now_us)
{
    return arp->gate_off_us && (now_us >= arp->gate_off_us ||
        (!arp->slide_link && arp->external.gate_end_tick &&
         arp->external.ticks >= arp->external.gate_end_tick));
}

static note_output_action_t poll_external(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us)
{
    arp_external_clock_t *clock = &arp->external;
    if (clock_timed_out(clock, now_us)) {
        forget_clock_samples(clock);
        return suspend_external(arp, output, bend, ARP_EXT_LOST);
    }
    if (arp->reevaluate) {
        arp->reevaluate = false;
        if (!current_source(arp).count) {
            reset_playback(arp);
            return note_output_stop(output, bend);
        }
    }
    bool note_due = clock->candidate_valid && clock->candidate.kind == RHYTHM_NOTE;
    bool rest_due = clock->candidate_valid && clock->candidate.kind == RHYTHM_REST;
    bool boundary_priority = note_due && (arp->full_gate || arp->slide_link) &&
        now_us <= arp->gate_off_us;
    bool end = clock->skipped_boundary ||
        (clock->candidate_valid && output->pending) ||
        (external_gate_due(arp, now_us) && !boundary_priority);
    if (end && !rest_due) {
        if (clock->skipped_boundary) arp->accent = false;
        clock->skipped_boundary = false;
        clock->gate_end_tick = 0;
        arp->gate_off_us = 0;
        arp->slide_link = false;
        if (output->gate_high || output->pending) {
            note_output_action_t action = note_output_end_pulse(output, bend);
            if (action.gate_changed) return action;
        }
    }
    if (!clock->candidate_valid) return note_output_poll(output, now_us);

    arp_step_t step = clock->candidate;
    clock->candidate_valid = false;
    if (rest_due) {
        clock->gate_end_tick = 0;
        clock->skipped_boundary = false;
    }
    if (!note_due) return output_step(arp, output, step, bend, now_us);

    uint32_t clocks = (uint32_t)clock->step_clocks * step.length;
    uint64_t nominal_us = (uint64_t)clocks * clock->step_interval_us;
    arp->full_gate = arp->gate_length == ARP_GATE_LENGTH_MAX;
    bool bounded = arp->full_gate || step.link_next;
    clock->gate_end_tick = arp->full_gate ? clock->boundary_tick + clocks : 0;
    uint64_t scaled_us = nominal_us * arp->gate_length / 100u;
    clock->nominal_gate_off_us = clock->boundary_us + scaled_us;
    uint64_t high_us = bounded ? nominal_us + clock->step_interval_us : scaled_us;
    arp->gate_off_us = clock->boundary_us + high_us;
    bool retrigger = output->gate_high && !connects_slide(arp, output, step);
    if (now_us + (retrigger ? NOTE_OUTPUT_LOW_MIN_US : 0u) >= arp->gate_off_us) {
        arp->gate_off_us = 0;
        clock->gate_end_tick = 0;
        arp->slide_link = false;
        arp->accent = false;
        return note_output_end_pulse(output, bend);
    }
    return output_step(arp, output, step, bend, now_us);
}

bool arp_due(const arp_t *arp, const note_output_t *output, uint64_t now_us)
{
    if (arp->clock_source == ARP_CLOCK_EXTERNAL) {
        return clock_timed_out(&arp->external, now_us) || arp->reevaluate ||
            arp->external.candidate_valid || external_gate_due(arp, now_us) ||
            (output->pending && now_us >= output->deadline_us);
    }
    return (arp->enabled && arp->reevaluate) ||
           (!arp->slide_link && arp->gate_off_us && now_us >= arp->gate_off_us) ||
           (arp->running && (now_us >= arp->step_us ||
                             (output->pending && now_us >= output->deadline_us)));
}

static bool retrigger_at_boundary(const arp_t *arp, const note_output_t *output, uint64_t now_us)
{
    if (!arp->running || !arp->full_gate || !output->gate_high ||
        arp->gate_off_us != arp->step_us) return false;
    uint64_t late = now_us - arp->step_us;
    return late < step_period(arp, arp->clock_divisor) &&
           late < step_period(arp, requested_divisor(arp)) / 2u &&
           rhythm_step(rhythm_preset(arp->rhythm), arp->rhythm_position) == RHYTHM_NOTE;
}

note_output_action_t arp_poll(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us)
{
    if (!arp_due(arp, output, now_us)) return (note_output_action_t){0};
    if (arp->clock_source == ARP_CLOCK_EXTERNAL) return poll_external(arp, output, bend, now_us);

    bool reevaluate = arp->reevaluate;
    arp->reevaluate = false;
    bool has_notes = arp->hold ? arp->held_count != 0 : note_manager_has_active_notes();
    if ((reevaluate || !has_notes) && !current_source(arp).count) {
        arp->running = false;
        arp->accent = false;
        arp->slide_link = false;
        arp->step_us = 0;
        if (output->pending) {
            reset_playback(arp);
            return note_output_stop(output, bend);
        }
    }
    /* 接続中は通常の下降期限を保留する。リズム変更やステップ欠落で解除する。 */
    if (arp->slide_link && now_us >= arp->step_us &&
        now_us - arp->step_us >= step_period(arp, arp->clock_divisor)) {
        arp->accent = false;
        arp->slide_link = false;
        arp->gate_off_us = 0;
        return note_output_end_pulse(output, bend);
    }
    /* 同時刻のNOTEに下降を任せ、LOWを挟んでから共通予約で再上昇する。 */
    if (!arp->slide_link && arp->gate_off_us && now_us >= arp->gate_off_us &&
        !retrigger_at_boundary(arp, output, now_us)) {
        arp->gate_off_us = 0;
        if (!has_notes) reset_playback(arp);
        else if (!arp->running) arp->reevaluate = true;
        return arp->running ? note_output_end_pulse(output, bend) : note_output_stop(output, bend);
    }
    if (!arp->running && arp->gate_off_us) return (note_output_action_t){0};
    if (arp->running && now_us < arp->step_us) {
        note_output_action_t action = note_output_poll(output, now_us);
        /* LOWの処理が遅れた分は実際の立ち上がりに合わせる。 */
        if (action.gate_changed && action.gate_high && !arp->full_gate)
            arp->gate_off_us += now_us - output->deadline_us;
        return action;
    }

    note_source_t source = current_source(arp);
    if (!source.count) {
        reset_playback(arp);
        return note_output_stop(output, bend);
    }
    if (!arp->running) return start_playback(arp, output, &source, bend, now_us);

    /* 期限を過ぎたRetriggerは、過去の音を後から立ち上げず次のステップへ進む。 */
    if (output->pending) {
        arp->accent = false;
        arp->slide_link = false;
        arp->gate_off_us = 0;
        (void)note_output_end_pulse(output, bend);
    }
    uint64_t skipped = 0;
    uint64_t grid_us = latest_grid(arp, now_us, &skipped);
    if (skipped) arp->accent = false;
    const rhythm_preset_t *preset = rhythm_preset(arp->rhythm);
    arp->rhythm_position = (uint8_t)((arp->rhythm_position + skipped) % preset->length);
    uint16_t divisor = requested_divisor(arp);
    uint32_t period = step_period(arp, divisor);
    /* 遅れたステップはリズム位置だけを進め、音程選択や発音をまとめて行わない。 */
    if (now_us - grid_us >= period / 2u) {
        arp->accent = false;
        arp->rhythm_position = (uint8_t)((arp->rhythm_position + 1u) % preset->length);
        uint16_t previous = arp->clock_divisor;
        advance_grid(arp, grid_us, previous, step_period(arp, previous));
        if (arp->slide_link) {
            arp->slide_link = false;
            arp->gate_off_us = 0;
            return note_output_end_pulse(output, bend);
        }
        return (note_output_action_t){0};
    }
    return play_step(arp, output, &source, bend, divisor, period, grid_us, now_us);
}

bool arp_storage_stopped(const arp_t *arp, const note_output_t *output)
{
    return !arp->running && !arp->held_count && !external_resumable(&arp->external) &&
        !arp->external.candidate_valid && note_playback_is_stopped(output);
}

void arp_sample_tempo(arp_t *arp, int32_t *filtered_q8, uint16_t raw)
{
    if (raw > POT_MAX) raw = POT_MAX;
    int32_t sample = (int32_t)((uint32_t)raw * POT_SCALE);
    if (*filtered_q8 < 0) *filtered_q8 = sample;
    else *filtered_q8 += (sample - *filtered_q8) / 8;
    /* 端点の到達と1 BPM刻みを両立し、丸めの境界に0.15 BPMの余裕を持たせる。 */
    uint32_t value = (uint32_t)*filtered_q8 * (ARP_MAX_BPM - ARP_MIN_BPM) / POT_MAX;
    uint32_t current = (arp->bpm - ARP_MIN_BPM) * POT_SCALE;
    if (value + 166u < current || value > current + 166u ||
        *filtered_q8 == sample) {
        arp_set_bpm(arp, ARP_MIN_BPM + (value + POT_SCALE / 2u) / POT_SCALE);
    }
}
