/* 時刻を直接与え、Glide・Bend・DAC保持を実時間待ちなしで検証する。 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "glide.h"
#include "note_playback.h"
#include "note_manager.h"

static const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};

static void test_linear_and_arrival(void)
{
    glide_t g;
    glide_output_t o;
    uint64_t now = UINT64_C(0x100000000);
    glide_init(&g, &config);
    o = glide_select(&g, 60, false, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, now);
    assert(o.changed && o.code == 2000 && !g.moving);
    o = glide_select(&g, 72, true, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, now + 1);
    assert(!o.changed && o.code == 2000 && g.moving);
    o = glide_update(&g, 8192, now + 250001, false);
    assert(o.changed && o.code == 2500);
    o = glide_update(&g, 8192, now + 250002, false);
    assert(!o.changed); /* 遅延分の再送を連続で埋め合わせない。 */
    o = glide_update(&g, 8192, now + 500001, false);
    assert(o.code == 3000 && !g.moving);
    o = glide_update(&g, 8192, now + 900000, false);
    assert(!o.changed);
    (void)glide_select(&g, 60, true, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, now + 1000000);
    assert(glide_update(&g, 8192, now + 1250000, false).code == 2500);
    assert(glide_update(&g, 8192, now + 1500000, false).code == 2000);
}

static void test_retarget_and_stop(void)
{
    glide_t g;
    glide_output_t o;
    glide_init(&g, &config);
    (void)glide_select(&g, 60, false, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 72, true, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1000);
    o = glide_update(&g, 8192, 251000, false);
    assert(o.code == 2500);
    /* 次の選択まで時刻が進んでも、最後に送ったcodeから移動する。 */
    o = glide_select(&g, 48, true, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 251900);
    assert(!o.changed && o.code == 2500);
    o = glide_update(&g, 8192, 501900, false);
    assert(o.code == 1750);
    glide_stop(&g, 8192);
    assert(!g.moving && g.last_code == 1750);
    assert(!glide_update(&g, 8192, 999999, false).changed);
    o = glide_update(&g, 16383, 999999, true);
    assert(o.changed && o.code == 1917); /* 停止基準へBendだけを加算。 */
    o = glide_select(&g, 60, false, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 16383, 1000000);
    assert(!o.changed && o.code == 1917); /* Bend反映後のDACから再開。 */
    o = glide_update(&g, 16383, 1500000, false);
    assert(o.code == 2167);
}

static void test_modes_and_settings(void)
{
    glide_t g;
    glide_init(&g, &config);
    (void)glide_select(&g, 60, false, 2, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 72, false, 2, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1);
    assert(!g.moving && g.last_code == 3000);
    (void)glide_select(&g, 60, true, 2, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 2);
    assert(g.moving); /* 押下が残るOff復帰にも同じ条件で適用。 */
    assert(glide_update(&g, 8192, 250002, false).code == 2500);
    /* RAM設定はselect以外に渡さない。進行中の所要時間は固定。 */
    assert(g.duration_us == 500000);
    (void)glide_select(&g, 48, true, 1, 0, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 250003);
    assert(!g.moving && g.last_code == 1000);
    (void)glide_select(&g, 60, true, 0, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 250004);
    assert(!g.moving && g.last_code == 2000);
    (void)glide_select(&g, 72, true, UINT32_MAX, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 250005);
    assert(!g.moving && g.last_code == 3000);
    (void)glide_select(&g, 60, true, 1, UINT32_MAX, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 250006);
    assert(g.moving && g.duration_us == 5000000);
    assert(glide_update(&g, 8192, 5250006, false).code == 2000);
}

static void test_bend_and_quantization(void)
{
    glide_t g;
    glide_output_t o;
    glide_init(&g, &config);
    assert(!glide_update(&g, 16383, 0, true).changed);
    (void)glide_select(&g, 60, false, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 72, true, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1000);
    assert(glide_update(&g, 8192, 251000, false).code == 2500);
    o = glide_update(&g, 16383, 251000, true);
    assert(o.changed && o.code == 2667);
    assert(g.start_us == 1000 && g.duration_us == 500000 && g.moving);
    assert(glide_update(&g, 8192, 251000, true).code == 2500);
    assert(glide_update(&g, 8192, 251000, true).changed == false);
    assert(glide_update(&g, 16383, 501000, false).code == 3167);
    assert(!g.moving);
    assert(glide_update(&g, 0, 501001, true).code == 2833);
    glide_stop(&g, 0);
    o = glide_select(&g, 61, false, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 600000);
    assert(!o.changed && o.code == 2833);
    assert(glide_update(&g, 8192, 1100000, false).code == 2083);
    /* codeが変わらない微小移動も周期処理でSPI再送しない。 */
    (void)glide_select(&g, 61, true, 1, 5000, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1200000);
    assert(!glide_update(&g, 8192, 1201000, false).changed);
}

static void test_saturation_and_off_compatibility(void)
{
    glide_t g;
    unsigned int note, bend;
    glide_init(&g, &config);
    for (note = 0; note < 128; ++note) {
        for (bend = 0; bend <= 16383; bend += 8191) {
            glide_output_t o = glide_select(&g, (uint8_t)note, true,
                GLIDE_OFF, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, (uint16_t)bend, note);
            assert(o.code == pitch_cv_voltage_to_dac_code(
                pitch_cv_calculate_voltage(&config, (uint8_t)note,
                                           (uint16_t)bend)));
        }
    }
    (void)glide_select(&g, 127, true, 0, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 16383, 0);
    assert(g.last_code == 4095);
    assert(!glide_select(&g, 60, true, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 16383, 1000).changed);
    assert(glide_update(&g, 16383, 501000, false).code == 2167);
    (void)glide_select(&g, 0, true, 0, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 0, 600000);
    assert(g.last_code == 0);
    assert(!glide_select(&g, 60, true, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 0, 600001).changed);
    assert(glide_update(&g, 0, 1100001, false).code == 1833);
    assert(pitch_cv_dac_code_to_voltage(UINT16_MAX) ==
           pitch_cv_dac_code_to_voltage(4095));
}

static void test_force_and_sampling(void)
{
    glide_t g;
    glide_output_t o;
    glide_init(&g, &config);
    (void)glide_select(&g, 60, false, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 72, true, 1, 500, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1000);
    assert(!glide_update(&g, 8192, 1500, false).changed);
    /* Gate High前の強制更新は周期未到達でもその時刻を反映する。 */
    o = glide_update(&g, 8192, 1500, true);
    assert(o.changed && o.code == 2001);
    assert(g.start_us == 1000 && g.moving);
    assert(!glide_update(&g, 8192, 2499, false).changed);
    assert(glide_update(&g, 8192, 2500, false).code == 2003);
    /* 到着直前の強制更新で次回周期が後ろへ動いても到着を逃さない。 */
    (void)glide_update(&g, 8192, 500999, true);
    o = glide_update(&g, 8192, 501000, false);
    assert(o.code == 3000 && !g.moving);
}


static void assert_duration(uint64_t actual, uint64_t expected, uint64_t tolerance)
{
    assert(actual >= expected - tolerance && actual <= expected + tolerance);
}

static void test_constant_rate_distances(void)
{
    const uint8_t intervals[] = {1, 4, 12};
    const uint64_t durations[] = {83333, 333333, 1000000};
    unsigned int i;
    for (i = 0; i < 3; ++i) {
        glide_t g;
        uint64_t up_duration, down_duration;
        uint16_t midpoint;
        glide_init(&g, &config);
        (void)glide_select(&g, 36, false, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 0);
        (void)glide_select(&g, (uint8_t)(36 + intervals[i]), true,
                           1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 1000);
        up_duration = g.duration_us;
        assert_duration(up_duration, durations[i], 1);
        assert(glide_update(&g, 8192, 13000, false).code == 12);
        midpoint = glide_update(&g, 8192, 1000 + up_duration / 2, false).code;
        assert(midpoint == pitch_cv_voltage_to_dac_code(
            pitch_cv_note_voltage(&config, (uint8_t)(36 + intervals[i])) / 2));
        (void)glide_update(&g, 8192, 1000 + up_duration, false);
        assert(!g.moving);
        (void)glide_select(&g, 36, true, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 2000000);
        down_duration = g.duration_us;
        /* 下降の開始点は実際の量子化codeなので、最大0.5mV分異なる。 */
        assert_duration(down_duration, up_duration, 501);
        {
            uint16_t initial = g.last_code;
            assert(glide_update(&g, 8192, 2012000, false).code == initial - 12);
        }
        midpoint = glide_update(&g, 8192, 2000000 + down_duration / 2, false).code;
        assert(midpoint <= (uint16_t)(intervals[i] * 1000 / 24 + 1));
        assert(midpoint >= (uint16_t)(intervals[i] * 1000 / 24));
        assert(glide_update(&g, 8192, 2000000 + down_duration, false).code == 0);
        assert(!g.moving);
        assert(!glide_update(&g, 8192, 4000000, false).changed);
    }
}

static void test_rate_retarget_settings_and_stop(void)
{
    glide_t g;
    glide_init(&g, &config);
    (void)glide_select(&g, 60, false, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 72, true, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 1000);
    assert(glide_update(&g, 8192, 251000, false).code == 2250);
    assert(!glide_select(&g, 48, true, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 251900).changed);
    assert(g.duration_us == 1250000);
    assert(glide_update(&g, 8192, 501900, false).code == 2000);
    glide_stop(&g, 8192);
    assert(glide_update(&g, 16383, 900000, true).code == 2167);
    assert(!glide_select(&g, 60, false, 1, 1000, 1, GLIDE_CURVE_LINEAR, 16383, 1000000).changed);
    assert_duration(g.duration_us, 333, 1);
    assert(glide_update(&g, 16383, 1000000 + g.duration_us, false).code == 2167);
    /* 更新APIに設定を渡さず、次の選択でだけ方式・調整値を取り込む。 */
    (void)glide_select(&g, 72, true, 1, 500, 0, GLIDE_CURVE_LINEAR, 8192, 2000000);
    assert(g.duration_us == 500000);
    (void)glide_update(&g, 8192, 2250000, false);
    assert(g.duration_us == 500000 && g.moving);
    (void)glide_select(&g, 60, true, 1, 1000, UINT32_MAX, GLIDE_CURVE_LINEAR, 8192, 2250100);
    assert(g.duration_us == 1000000); /* 不正方式は時間一定。 */
    (void)glide_select(&g, 72, false, 2, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 2250200);
    assert(!g.moving && g.last_code == 3000);
    (void)glide_select(&g, 60, true, 2, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 2250300);
    assert(g.moving && g.duration_us == 1000000);
    (void)glide_select(&g, 48, true, 0, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 2250400);
    assert(!g.moving && g.last_code == 1000);
}

static void test_rate_boundaries_bend_and_saturation(void)
{
    glide_t g;
    uint64_t start, duration;
    glide_init(&g, &config);
    (void)glide_select(&g, 60, false, 1, 5000, 1, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 84, true, 1, UINT32_MAX, 1, GLIDE_CURVE_LINEAR, 8192, 1000);
    assert(g.duration_us == 10000000); /* 調整上限と実際の所要時間を分離。 */
    assert(glide_update(&g, 8192, 5001000, false).code == 3000);
    assert(g.moving);
    (void)glide_update(&g, 16383, 5001000, true);
    assert(g.start_us == 1000 && g.duration_us == 10000000);
    assert(glide_update(&g, 8192, 10001000, false).code == 4000);
    assert(!g.moving);
    (void)glide_select(&g, 60, true, 1, 0, 1, GLIDE_CURVE_LINEAR, 8192, 10002000);
    assert(!g.moving && g.last_code == 2000);
    (void)glide_select(&g, 60, true, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 10003000);
    assert(!g.moving && g.duration_us == 0);
    /* 目標は2.083333V、送信済み2.083Vとの差は約333us。 */
    (void)glide_select(&g, 61, true, 0, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 10004000);
    (void)glide_select(&g, 61, true, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 10005000);
    assert_duration(g.duration_us, 333, 1);
    assert(!glide_update(&g, 8192, 10005000 + g.duration_us, false).changed);
    assert(!g.moving);
    g.last_code = 2083;
    (void)glide_select(&g, 61, true, 1, 1, 1, GLIDE_CURVE_LINEAR, 8192, 10006000);
    assert(g.duration_us == 1);
    (void)glide_update(&g, 8192, 10006001, false);
    assert(!g.moving);
    (void)glide_select(&g, 60, true, 0, 1000, 1, GLIDE_CURVE_LINEAR, 8192, 0);
    (void)glide_select(&g, 127, true, 1, 5000, 1, GLIDE_CURVE_LINEAR, 8192, 1000);
    duration = g.duration_us;
    assert(duration > 25000000 && duration < 28000000);
    assert(glide_update(&g, 8192, 15001000, false).code == 4095 && g.moving);
    assert(!glide_update(&g, 8192, 20001000, false).changed && g.moving);
    (void)glide_update(&g, 8192, 1000 + duration, false);
    assert(!g.moving && g.last_code == 4095); /* 平坦でも内部は到着する。 */
    assert(!glide_select(&g, 0, true, 1, 5000, 1, GLIDE_CURVE_LINEAR, 8192, 30000000).changed);
    duration = g.duration_us;
    (void)glide_update(&g, 8192, 30000000 + duration - 1000, false);
    assert(g.moving && g.last_code == 0);
    (void)glide_update(&g, 8192, 30000000 + duration, false);
    assert(!g.moving);
    /* 時刻加算の巻き戻りを防ぎ、経過時間は引き算だけで求める。 */
    start = UINT64_MAX - 200;
    (void)glide_select(&g, 60, true, 0, 0, 1, GLIDE_CURVE_LINEAR, 8192, start);
    (void)glide_select(&g, 72, true, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, start);
    assert(g.next_update_us == UINT64_MAX);
    assert(!glide_update(&g, 8192, start + 100, false).changed);
    assert(!glide_update(&g, 8192, start - 1, false).changed);
    (void)glide_update(&g, 8192, UINT64_MAX, false);
    assert(g.moving && g.next_update_us == UINT64_MAX);
}

/* mainと同じ「音程選択／全解除停止」をGate管理と組み合わせる。 */
static void apply_rate_action(note_output_t *output, note_output_action_t a,
                              bool overlap, uint64_t now)
{
    if (a.pitch_changed) {
        (void)note_output_select_pitch(output, a.note, overlap, 1, 1000, 1, GLIDE_CURVE_LINEAR, 8192, now);
    }
    if (a.gate_changed && a.gate_high) {
        (void)note_output_update_pitch(output, 8192, now, true);
    }
}

static void test_rate_gate_integration(void)
{
    unsigned int gate_mode, release;
    for (gate_mode = 0; gate_mode < 2; ++gate_mode) {
        for (release = 0; release < 2; ++release) {
            note_output_t n;
            note_output_action_t a;
            uint64_t selected;
            uint16_t held;
            note_playback_init(&n, &config);
            a = note_playback_on(&n, 60, gate_mode, 100000, 0);
            apply_rate_action(&n, a, false, 0);
            a = note_playback_on(&n, 72, gate_mode, 100000, 1000);
            apply_rate_action(&n, a, true, 1000);
            assert(n.glide.moving && n.pending == (gate_mode == 1));
            selected = n.glide.start_us;
            a = note_playback_on(&n, 72, gate_mode, 100000, 2000);
            apply_rate_action(&n, a, true, 2000);
            assert(n.glide.start_us == selected); /* current重複で再開始しない。 */
            a = note_playback_on(&n, 60, gate_mode, 100000, 3000);
            apply_rate_action(&n, a, true, 3000);
            assert(a.pitch_changed && !a.gate_changed); /* 別の保持ノートの重複。 */
            a = note_playback_on(&n, 72, gate_mode, 100000, 4000);
            apply_rate_action(&n, a, true, 4000);
            assert(!a.gate_changed);
            (void)note_output_update_pitch(&n, 8192, 51000, false);
            a = note_playback_off(&n, 72, 8192);
            apply_rate_action(&n, a, true, 51001);
            assert(n.glide.moving && n.glide.target_voltage == 2.0f);
            assert(!a.gate_changed && n.pending == (gate_mode == 1));
            held = n.glide.last_code;
            a = release == 0 ? note_playback_off(&n, 60, 8192) : note_playback_clear(&n, 8192);
            apply_rate_action(&n, a, false, 52000);
            assert(!n.glide.moving && !n.pending && !n.gate_high);
            a = note_output_poll(&n, 200000);
            apply_rate_action(&n, a, false, 200000);
            assert(!a.gate_changed && !note_output_update_pitch(&n, 8192, 200000, false).changed);
            assert(n.glide.last_code == held);
            a = note_playback_on(&n, 60, gate_mode, 100000, 300000);
            apply_rate_action(&n, a, false, 300000);
            a = note_playback_on(&n, 72, gate_mode, 100000, 400000);
            apply_rate_action(&n, a, true, 400000);
            a = note_output_poll(&n, 500000);
            apply_rate_action(&n, a, true, 500000);
            /* mainはGate予約処理の後に通常のCV周期更新も実行する。 */
            (void)note_output_update_pitch(&n, 8192, 500000, false);
            assert(n.gate_high && !n.pending && n.glide.moving);
            assert(n.glide.last_code > held); /* Gate High時も現在位置へ追従する。 */
        }
    }
}


static void test_curve_shapes(void)
{
    const uint16_t midpoint[] = {2500, 2750, 2250};
    unsigned int curve, direction;
    for (curve = 0; curve < 3; ++curve) {
        for (direction = 0; direction < 2; ++direction) {
            glide_t g;
            uint8_t from = direction == 0 ? 60 : 72;
            uint8_t to = direction == 0 ? 72 : 60;
            uint16_t initial = direction == 0 ? 2000 : 3000;
            uint16_t target = direction == 0 ? 3000 : 2000;
            uint16_t middle = direction == 0 ? midpoint[curve] :
                (uint16_t)(5000 - midpoint[curve]);
            uint16_t previous = initial;
            uint64_t elapsed;
            glide_init(&g, &config);
            (void)glide_select(&g, from, false, 1, 1000, 0, curve, 8192, 0);
            assert(!g.moving && g.last_code == initial);
            assert(!glide_select(&g, to, true, 1, 1000, 0, curve, 8192, 1000).changed);
            assert(glide_update(&g, 8192, 1000, true).code == initial);
            for (elapsed = 10000; elapsed <= 1000000; elapsed += 10000) {
                uint16_t code = glide_update(&g, 8192, 1000 + elapsed, false).code;
                assert(direction == 0 ? code >= previous && code <= target :
                                       code <= previous && code >= target);
                if (elapsed == 500000) assert(code == middle);
                previous = code;
            }
            assert(!g.moving && g.last_code == target);
            assert(!glide_update(&g, 8192, 2000000, false).changed);
            assert(glide_update(&g, 8192, 2000000, true).code == target);
        }
    }
}

static void test_curve_retarget_bend_and_stop(void)
{
    glide_t g;
    uint32_t setting = 1;
    glide_init(&g, &config);
    (void)glide_select(&g, 60, false, 1, 1000, 0, setting, 8192, 0);
    (void)glide_select(&g, 72, true, 1, 1000, 0, setting, 8192, 1000);
    setting = 2; /* RAM相当の値だけを変えても、保存した形状は変わらない。 */
    assert(glide_update(&g, 8192, 501000, false).code == 2750 && g.curve == 1);
    assert(glide_update(&g, 16383, 501000, true).code == 2917);
    assert(g.start_us == 1000 && g.duration_us == 1000000 && g.curve == 1);
    assert(!glide_select(&g, 60, true, 1, 1000, 0, setting, 16383, 501100).changed);
    assert(g.curve == 2);
    /* Bend除去後の開始基準は約2.750333V。半分の時刻で25%だけ戻る。 */
    assert(glide_update(&g, 16383, 1001100, false).code == 2729);
    glide_stop(&g, 16383);
    assert(glide_update(&g, 0, 2000000, true).code == 2396);
    assert(!glide_select(&g, 72, false, 1, 1000, 0, 1, 0, 2000000).changed);
    assert(glide_update(&g, 0, 3000000, false).code == 2833 && !g.moving);
}

static void test_curve_modes_and_settings(void)
{
    glide_t g;
    uint32_t curve;
    glide_init(&g, &config);
    for (curve = 0; curve < 3; ++curve) {
        (void)glide_select(&g, 60, true, 0, 1000, 0, curve, 8192, 0);
        assert(!g.moving && g.last_code == 2000);
        (void)glide_select(&g, 72, true, 1, 0, 0, curve, 8192, 1);
        assert(!g.moving && g.last_code == 3000);
        (void)glide_select(&g, 60, false, 2, 1000, 0, curve, 8192, 2);
        assert(!g.moving && g.last_code == 2000);
        (void)glide_select(&g, 72, true, 2, 1000, 0, curve, 8192, 3);
        assert(g.moving && g.curve == curve);
        (void)glide_update(&g, 8192, 1000003, false);
    }
    (void)glide_select(&g, 60, true, 0, 1000, 0, 0, 8192, 0);
    (void)glide_select(&g, 72, true, 1, 1000, UINT32_MAX, UINT32_MAX, 8192, 1000);
    assert(g.curve == 0 && g.duration_us == 1000000);
    assert(glide_update(&g, 8192, 501000, false).code == 2500);
    for (curve = 1; curve < 3; ++curve) {
        uint32_t ram_curve = curve;
        (void)glide_select(&g, 60, true, 0, 1000, 0, 0, 8192, 0);
        (void)glide_select(&g, 64, true, 1, 1000, 1, ram_curve, 8192, 1000);
        assert(g.curve == 0 && ram_curve == curve);
        assert_duration(g.duration_us, 333333, 1);
        assert(glide_update(&g, 8192, 1000 + g.duration_us / 2, false).code == 2167);
        (void)glide_update(&g, 8192, 1000 + g.duration_us, false);
        (void)glide_select(&g, 60, true, 1, 1000, 0, ram_curve, 8192, 500000);
        assert(g.curve == curve && g.duration_us == 1000000);
    }
}

static void test_release_bend_and_gate(void)
{
    for (unsigned int gate_mode = 0; gate_mode < 2; ++gate_mode) {
        for (unsigned int release = 0; release < 2; ++release) {
            note_output_t n;
            note_playback_init(&n, &config);
            (void)note_playback_clear(&n, 16383); /* 起動前CC123相当。 */
            assert(!n.glide.has_note && !note_output_update_pitch(&n, 16383, 0, true).changed);
            apply_rate_action(&n, note_playback_on(&n, 60, gate_mode, 100000, 0), false, 0);
            apply_rate_action(&n, note_playback_on(&n, 72, gate_mode, 100000, 1000), true, 1000);
            assert(note_output_update_pitch(&n, 16383, 51000, true).code == 2217);
            /* 残存ノートへの復帰では停止しない。 */
            note_output_action_t a = note_playback_off(&n, 72, 16383);
            assert(a.pitch_changed && note_manager_has_active_notes());
            (void)note_output_select_pitch(&n, a.note, true, 1, 1000, 1, 0, 16383, 52000);
            assert(n.glide.active && n.glide.last_note == 60);
            a = release == 0 ? note_playback_off(&n, 60, 16383) : note_playback_clear(&n, 16383);
            (void)a;
            float base = n.glide.stopped_voltage;
            uint16_t held = n.glide.last_code;
            assert(held == 2217 && !n.glide.active && !n.glide.moving);
            assert(!n.gate_high && !n.pending);
            for (unsigned int i = 0; i < 20; ++i) {
                assert(note_output_update_pitch(&n, 0, 100000 + i, true).code == 1884);
                /* 停止後のCC123・未保持Offでも基準を再固定しない。 */
                (void)note_playback_clear(&n, 0);
                (void)note_playback_off(&n, 99, 0);
                assert(note_output_update_pitch(&n, 8192, 200000 + i, true).code == 2050);
                assert(note_output_update_pitch(&n, 16383, 300000 + i, true).code == held);
                assert(n.glide.stopped_voltage == base && n.glide.last_note == 60);
                assert(!n.glide.active && !n.glide.moving && !n.pending && !n.gate_high);
                assert(!note_output_poll(&n, 500000 + i).gate_changed);
            }
        }
    }
}
static void test_release_saturation_and_next_modes(void)
{
    for (unsigned int high = 0; high < 2; ++high) {
        glide_t g;
        uint16_t bend = high ? 16383 : 0;
        glide_init(&g, &config);
        (void)glide_select(&g, 60, false, 1, 1000, 0, 0, bend, 0);
        (void)glide_select(&g, high ? 127 : 0, true, 1, 1000, 0, 0, bend, 1);
        (void)glide_update(&g, bend, 500001, false);
        assert(g.moving && g.last_code == (high ? 4095 : 0));
        uint16_t held = g.last_code;
        glide_stop(&g, bend);
        float base = g.stopped_voltage;
        assert(glide_update(&g, 8192, 100, true).code == (high ? 3928 : 167));
        assert(glide_update(&g, bend, 101, true).code == held);
        assert(g.stopped_voltage == base);
    }
    for (uint32_t mode = 0; mode <= 2; ++mode) {
        for (unsigned int zero = 0; zero < 2; ++zero) {
            glide_t g;
            glide_init(&g, &config);
            (void)glide_select(&g, 60, false, mode, 1000, 0, 0, 16383, 0);
            assert(g.last_code == 2167 && !g.moving); /* 起動前に保存したBend相当。 */
            glide_stop(&g, 16383);
            (void)glide_update(&g, 0, 100, true);
            uint16_t latest = g.last_code;
            glide_output_t o = glide_select(&g, 72, false, mode,
                zero ? 0 : 1000, 0, 0, 0, 200);
            assert(g.last_note == 72 && g.active);
            if (mode == 1 && !zero) {
                assert(g.moving && !o.changed && o.code == latest);
                assert(glide_update(&g, 0, 1000200, false).code == 2833);
            } else {
                assert(!g.moving && o.code == 2833);
            }
        }
    }
}
static void test_continuous_retrigger_playback(void)
{
    note_output_t notes;
    note_playback_init(&notes, &config);

    note_output_action_t action = note_playback_on(&notes, 60, NOTE_OUTPUT_RETRIGGER, 5000, 0);
    assert(action.pitch_changed && action.note == 60 && action.gate_changed && action.gate_high);
    assert(note_output_select_pitch(&notes, action.note, false, GLIDE_ALWAYS, 10,
                        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 0).code == 2000);
    assert(notes.glide.active && !notes.glide.moving);

    action = note_playback_on(&notes, 72, NOTE_OUTPUT_RETRIGGER, 5000, 1000);
    assert(action.pitch_changed && action.note == 72 && action.gate_changed && !action.gate_high);
    assert(notes.pending && notes.deadline_us == 6000);
    assert(!note_output_select_pitch(&notes, action.note, true, GLIDE_ALWAYS, 10,
                         GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1000).changed);
    assert(notes.glide.moving && note_output_update_pitch(&notes, 8192, 2000, false).code == 2100);

    /* Low期間中に既存ノートが優先され、そのOffで元の目標に戻っても期限を維持する。 */
    action = note_playback_on(&notes, 60, NOTE_OUTPUT_RETRIGGER, 5000, 2500);
    assert(action.pitch_changed && action.note == 60 && !action.gate_changed);
    assert(note_manager_active_count() == 2 && notes.deadline_us == 6000);
    assert(!note_output_select_pitch(&notes, action.note, true, GLIDE_ALWAYS, 10,
                         GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 2500).changed);
    action = note_playback_off(&notes, 60, 8192);
    assert(action.pitch_changed && action.note == 72 && !action.gate_changed);
    assert(note_manager_active_count() == 1 && notes.deadline_us == 6000);
    assert(!note_output_select_pitch(&notes, action.note, true, GLIDE_ALWAYS, 10,
                         GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 3000).changed);
    assert(notes.glide.moving && notes.glide.last_code == 2100);
    assert(!note_output_poll(&notes, 5999).gate_changed);
    action = note_output_poll(&notes, 6000);
    assert(action.gate_changed && action.gate_high && !notes.pending);
    assert(note_output_update_pitch(&notes, 8192, 6000, true).code == 2370);

    action = note_playback_off(&notes, 72, 8192);
    assert(action.gate_changed && !action.gate_high && !action.pitch_changed);
    assert(!note_manager_has_active_notes() && !notes.pending);
    assert(!notes.glide.active && !notes.glide.moving && notes.glide.last_code == 2370);
    const float stopped = notes.glide.stopped_voltage;
    assert(stopped == pitch_cv_dac_code_to_voltage(2370));
    assert(note_output_update_pitch(&notes, 16383, 7000, true).code == 2537);
    assert(notes.glide.stopped_voltage == stopped);

    action = note_playback_on(&notes, 60, NOTE_OUTPUT_RETRIGGER, 5000, 8000);
    assert(action.pitch_changed && action.gate_changed && action.gate_high && !notes.pending);
    /* 起動後の初音とは異なり、ALWAYSでは全解除後も最後のDAC値から移動する。 */
    assert(!note_output_select_pitch(&notes, action.note, false, GLIDE_ALWAYS, 10,
                         GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 16383, 8000).changed);
    assert(notes.glide.active && notes.glide.moving && notes.glide.last_code == 2537);
    assert(!note_output_poll(&notes, 18000).gate_changed);
    assert(note_output_update_pitch(&notes, 16383, 18000, false).code == 2167 && !notes.glide.moving);
}

int main(void)
{
    test_release_bend_and_gate();
    test_release_saturation_and_next_modes();
    test_linear_and_arrival();
    test_retarget_and_stop();
    test_modes_and_settings();
    test_bend_and_quantization();
    test_saturation_and_off_compatibility();
    test_force_and_sampling();
    test_constant_rate_distances();
    test_rate_retarget_settings_and_stop();
    test_rate_boundaries_bend_and_saturation();
    test_rate_gate_integration();
    test_continuous_retrigger_playback();
    test_curve_shapes();
    test_curve_retarget_bend_and_stop();
    test_curve_modes_and_settings();
    puts("glide_test: all tests passed");
    return 0;
}
