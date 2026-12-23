/* 実時間を待たず、押下順とGateの期限・取消をホスト上で検証する。 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "note_manager.h"
#include "note_playback.h"

static void test_legato_and_release(void)
{
    note_output_t state;
    note_output_action_t a;
    note_playback_init(&state, &(pitch_cv_config_t){0});
    a = note_playback_on(&state, 60, 0, 5000, 0);
    assert(a.pitch_changed && a.note == 60 && a.gate_changed && a.gate_high);
    a = note_playback_on(&state, 64, 0, 5000, 10);
    assert(a.pitch_changed && a.note == 64 && !a.gate_changed);
    assert(state.gate_high && !state.pending);
    a = note_playback_off(&state, 70, 8192);
    assert(!a.pitch_changed && !a.gate_changed);
    a = note_playback_off(&state, 64, 8192);
    assert(a.pitch_changed && a.note == 60 && !a.gate_changed);
    a = note_playback_off(&state, 60, 8192);
    assert(!a.pitch_changed && a.gate_changed && !a.gate_high);
}

static void test_deadline_and_return(void)
{
    note_output_t state;
    note_output_action_t a;
    note_playback_init(&state, &(pitch_cv_config_t){0});
    (void)note_playback_on(&state, 60, 1, 5000, 100);
    a = note_playback_on(&state, 64, 1, 5000, 200);
    assert(a.pitch_changed && a.gate_changed && !a.gate_high);
    assert(state.pending && state.deadline_us == 5200);
    a = note_output_poll(&state, 5199);
    assert(!a.gate_changed && state.pending);
    a = note_output_poll(&state, 5200);
    assert(a.gate_changed && a.gate_high && !state.pending);
    a = note_output_poll(&state, 5201);
    assert(!a.gate_changed);
    a = note_playback_off(&state, 64, 8192);
    assert(a.pitch_changed && a.note == 60 && !a.gate_changed);
    assert(state.gate_high && !state.pending);
}

static void test_duplicate_notes(void)
{
    note_output_t state;
    note_output_action_t a;
    note_playback_init(&state, &(pitch_cv_config_t){0});
    (void)note_playback_on(&state, 60, 0, 5000, 0);
    (void)note_playback_on(&state, 64, 0, 5000, 1);
    a = note_playback_on(&state, 60, 1, 5000, 2);
    assert(a.pitch_changed && a.note == 60 && !a.gate_changed);
    assert(state.gate_high && !state.pending && note_manager_active_count() == 2);
    a = note_playback_on(&state, 60, 1, 5000, 3);
    assert(!a.pitch_changed && !a.gate_changed && !state.pending);
    a = note_playback_off(&state, 60, 8192);
    assert(a.pitch_changed && a.note == 64 && !a.gate_changed);
}

static void test_inputs_during_low(void)
{
    note_output_t state;
    note_output_action_t a;
    note_playback_init(&state, &(pitch_cv_config_t){0});
    (void)note_playback_on(&state, 60, 1, 5000, 0);
    (void)note_playback_on(&state, 64, 1, 5000, 100);
    a = note_playback_on(&state, 67, 1, 100000, 200);
    assert(a.pitch_changed && a.note == 67 && !a.gate_changed);
    assert(state.deadline_us == 5100 && !state.gate_high);
    a = note_playback_on(&state, 60, 0, 100, 300);
    assert(a.pitch_changed && a.note == 60 && !a.gate_changed);
    assert(state.deadline_us == 5100);
    a = note_playback_off(&state, 60, 8192);
    assert(a.pitch_changed && a.note == 67 && !a.gate_changed);
    a = note_playback_off(&state, 70, 8192);
    assert(!a.pitch_changed && state.deadline_us == 5100);
    a = note_playback_off(&state, 64, 8192);
    assert(!a.pitch_changed && !a.gate_changed && state.deadline_us == 5100);
    a = note_output_poll(&state, 5100);
    assert(a.gate_changed && a.gate_high);
    /* 次の新規ノートで初めて変更した設定を使う。 */
    a = note_playback_on(&state, 69, 0, 100, 5200);
    assert(a.pitch_changed && !a.gate_changed && !state.pending);
    a = note_playback_on(&state, 71, 1, 100, 5300);
    assert(a.gate_changed && !a.gate_high && state.deadline_us == 5400);
}

static void test_cancellation(void)
{
    note_output_t state;
    note_output_action_t a;
    note_playback_init(&state, &(pitch_cv_config_t){0});
    (void)note_playback_on(&state, 60, 1, 5000, 0);
    (void)note_playback_on(&state, 64, 1, 5000, 100);
    (void)note_playback_off(&state, 64, 8192);
    a = note_playback_off(&state, 60, 8192);
    assert(!a.pitch_changed && !state.pending && !state.gate_high);
    a = note_output_poll(&state, 5100);
    assert(!a.gate_changed && !state.gate_high);
    a = note_playback_on(&state, 67, 1, 5000, 5200);
    assert(a.pitch_changed && a.gate_changed && a.gate_high);
    (void)note_playback_on(&state, 69, 1, 5000, 5300);
    a = note_playback_clear(&state, 8192);
    assert(!a.pitch_changed && !state.pending && !state.gate_high);
    assert(!note_manager_has_active_notes());
    a = note_output_poll(&state, 20000);
    assert(!a.gate_changed);
    /* 取り消し後の単音は古い予約に関係なく直ちにHighへ戻せる。 */
    a = note_playback_on(&state, 60, 1, 5000, 20001);
    assert(a.pitch_changed && a.gate_changed && a.gate_high && !state.pending);
    a = note_playback_clear(&state, 8192);
    assert(a.gate_changed && !a.gate_high);
    a = note_playback_clear(&state, 8192);
    assert(!a.gate_changed);
    (void)note_playback_on(&state, 60, 0, 5000, 21000);
    a = note_playback_clear(&state, 8192);
    assert(a.gate_changed && !a.gate_high);
}

static void test_ranges_and_long_uptime(void)
{
    note_output_t state;
    note_output_action_t a;
    uint64_t now = UINT64_C(0x100000000);
    note_playback_init(&state, &(pitch_cv_config_t){0});
    (void)note_playback_on(&state, 0, 1, 0, now);
    a = note_playback_on(&state, 127, 99, 0, now + 1);
    assert(a.pitch_changed && !a.gate_changed && !state.pending);
    a = note_playback_on(&state, 128, 1, 5000, now + 2);
    assert(!a.pitch_changed && !a.gate_changed);
    (void)note_playback_on(&state, 60, 1, 0, now + 3);
    assert(state.deadline_us == now + 103);
    (void)note_output_poll(&state, now + 103);
    (void)note_playback_on(&state, 64, 1, UINT32_MAX, now + 104);
    assert(state.deadline_us == now + 100104);
    a = note_output_poll(&state, now + 100105);
    assert(a.gate_changed && a.gate_high);
}

static void select_playback_pitch(note_output_t *out, uint8_t note, uint32_t gate_mode,
                                  uint32_t glide_mode, uint32_t ms, uint64_t now)
{
    bool overlap = note_manager_has_active_notes();
    note_output_action_t action = note_playback_on(out, note, gate_mode, 100, now);
    assert(action.pitch_changed);
    (void)note_output_select_pitch(out, action.note, overlap, glide_mode, ms,
                                  GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, now);
}

static void test_glide_after_release(void)
{
    const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};
    for (uint32_t gate_mode = NOTE_OUTPUT_LEGATO; gate_mode <= NOTE_OUTPUT_RETRIGGER; ++gate_mode) {
        note_output_t out;
        note_playback_init(&out, &config);
        select_playback_pitch(&out, 60, gate_mode, GLIDE_LEGATO_ONLY, 500, 0);
        assert(!out.glide.moving);
        (void)note_playback_off(&out, 60, 8192);
        select_playback_pitch(&out, 64, gate_mode, GLIDE_LEGATO_ONLY, 500, 1000);
        assert(!out.glide.moving);
        select_playback_pitch(&out, 67, gate_mode, GLIDE_LEGATO_ONLY, 500, 2000);
        assert(out.glide.moving);
        select_playback_pitch(&out, 71, gate_mode, GLIDE_LEGATO_ONLY, 0, 3000);
        assert(!out.glide.moving);
        (void)note_playback_clear(&out, 8192);
        select_playback_pitch(&out, 60, gate_mode, GLIDE_ALWAYS, 500, 4000);
        assert(out.glide.moving);
    }
}

static void test_finish_glide(void)
{
    const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};
    const uint16_t bend = 10000;
    for (uint32_t rate = GLIDE_TIME_CONSTANT; rate <= GLIDE_RATE_CONSTANT; ++rate) {
        note_output_t out;
        note_playback_init(&out, &config);
        select_playback_pitch(&out, 60, NOTE_OUTPUT_LEGATO, GLIDE_OFF, 500, 0);
        (void)note_playback_on(&out, 72, NOTE_OUTPUT_LEGATO, 100, 1000);
        (void)note_output_select_pitch(&out, 72, true, GLIDE_LEGATO_ONLY, 500,
                                       rate, GLIDE_CURVE_LINEAR, bend, 1000);
        assert(out.glide.moving && out.gate_high);
        glide_output_t result = glide_finish(&out.glide, bend);
        assert(result.changed && !out.glide.moving && out.glide.active && out.gate_high);
        glide_t reference;
        glide_init(&reference, &config);
        glide_output_t immediate = glide_select(&reference, 72, true, GLIDE_OFF, 500,
                                               rate, GLIDE_CURVE_LINEAR, bend, 1000);
        assert(result.code == immediate.code);
        assert(!glide_finish(&out.glide, bend).changed);
        assert(!note_output_update_pitch(&out, bend, 500000, false).changed);
        (void)note_playback_on(&out, 67, NOTE_OUTPUT_LEGATO, 100, 501000);
        (void)note_output_select_pitch(&out, 67, true, GLIDE_OFF, 900,
                                       rate, GLIDE_CURVE_LINEAR, bend, 501000);
        assert(!out.glide.moving && out.gate_high);
        (void)note_playback_on(&out, 72, NOTE_OUTPUT_LEGATO, 100, 502000);
        (void)note_output_select_pitch(&out, 72, true, GLIDE_ALWAYS, 900,
                                       rate, GLIDE_CURVE_LINEAR, bend, 502000);
        assert(out.glide.moving && out.gate_high);
        if (rate == GLIDE_TIME_CONSTANT) assert(out.glide.duration_us == 900000);
    }
}

int main(void)
{
    test_glide_after_release();
    test_finish_glide();
    test_legato_and_release();
    test_deadline_and_return();
    test_duplicate_notes();
    test_inputs_during_low();
    test_cancellation();
    test_ranges_and_long_uptime();
    puts("note_output_test: all tests passed");
    return 0;
}
