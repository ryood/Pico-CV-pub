/* POT換算と入力源切替を、実時間待ち・ADCなしで確認する。 */
#include <assert.h>
#include <stdio.h>
#include "glide_time_control.h"
#include "glide.h"
static void test_mapping(void)
{
    uint32_t previous = 0;
    assert(glide_time_control_map(0, 0) == 0);
    assert(glide_time_control_map(41, 0) == 0);
    assert(glide_time_control_map(4054, 0) == 5000);
    assert(glide_time_control_map(4095, 0) == 5000);
    assert(glide_time_control_map(2047.5f, 0) == 2500);
    assert(glide_time_control_map(-1, 0) == 0);
    assert(glide_time_control_map(5000, 0) == 5000);
    for (uint32_t raw = 0; raw <= 4095; ++raw) {
        uint32_t time = glide_time_control_map((float)raw, 0);
        assert(time >= previous && time <= 5000);
        previous = time;
    }
}
static void test_quadratic_mapping(void)
{
    const float positions[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
    const uint32_t expected[] = {50, 313, 1250, 2813, 5000};
    for (unsigned int i = 0; i < sizeof(positions) / sizeof(positions[0]); ++i) {
        float raw = (float)GLIDE_POT_ADC_LOW + positions[i] *
            (float)(GLIDE_POT_ADC_HIGH - GLIDE_POT_ADC_LOW);
        assert(glide_time_control_map(raw, 1) == expected[i]);
    }
    for (uint32_t mapping = 0; mapping <= 2; ++mapping) {
        uint32_t previous = 0;
        assert(glide_time_control_map(0, mapping) == 0);
        assert(glide_time_control_map(41, mapping) == 0);
        assert(glide_time_control_map(4054, mapping) == 5000);
        assert(glide_time_control_map(4095, mapping) == 5000);
        for (uint32_t raw = 0; raw <= 4095; ++raw) {
            uint32_t time = glide_time_control_map((float)raw, mapping);
            assert(time >= previous && time <= 5000);
            if (mapping != GLIDE_POT_MAPPING_CUBIC) {
                float x = raw <= 41 ? 0.0f : raw >= 4054 ? 1.0f :
                    ((float)raw - 41.0f) / 4013.0f;
                if (mapping == GLIDE_POT_MAPPING_QUADRATIC) x *= x;
                assert(time == (uint32_t)(5000.0f * x + 0.5f));
            }
            previous = time;
        }
    }
    assert(glide_time_control_map(2047.5f, GLIDE_POT_MAPPING_CUBIC) == 625);
    assert(glide_time_control_map(2047.5f, UINT32_MAX) == 2500);
}
static void test_mapping_change_latching(void)
{
    const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};
    glide_time_control_t pot;
    glide_t glide;
    glide_time_control_init(&pot);
    glide_time_control_refresh(&pot, 1);
    assert(pot.time_ms == 0 && !pot.initialized);
    glide_time_control_sample(&pot, 2048, 0);
    uint32_t linear = pot.time_ms;
    float filtered = pot.filtered_raw;
    glide_init(&glide, &config);
    (void)glide_select(&glide, 60, false, 1, linear, 0, 0, 8192, 0);
    (void)glide_select(&glide, 72, true, 1,
        glide_time_control_select(&pot, 1, 1000), 0, 0, 8192, 1000);
    uint64_t duration = glide.duration_us;
    glide_time_control_refresh(&pot, 1);
    assert(pot.filtered_raw == filtered && pot.time_ms < linear);
    assert(glide.duration_us == duration);
    assert(glide_update(&glide, 8192, 1000 + duration / 2, true).code == 2500);
    (void)glide_select(&glide, 60, true, 1,
        glide_time_control_select(&pot, 1, 1000), 0, 2, 8192, 1000 + duration / 2);
    assert(glide.duration_us == (uint64_t)pot.time_ms * 1000);
    assert(glide.curve == 2); /* POT換算と音程補間形状は独立。 */
    assert(glide_time_control_select(&pot, 0, 1000) == 1000);
    assert(glide_time_control_select(&pot, 2, 1000) == 1000);
    glide_time_control_refresh(&pot, GLIDE_POT_MAPPING_CUBIC);
    assert(pot.time_ms == 625);
    for (uint32_t rate = GLIDE_TIME_CONSTANT; rate <= GLIDE_RATE_CONSTANT; ++rate) {
        glide_init(&glide, &config);
        (void)glide_select(&glide, 60, false, GLIDE_OFF, 0, rate, 0, 8192, 0);
        (void)glide_select(&glide, 84, true, GLIDE_ALWAYS, pot.time_ms, rate, 0, 8192, 1);
        assert(glide.duration_us == (rate == GLIDE_RATE_CONSTANT ? 1250000u : 625000u));
    }
    glide_time_control_sample(&pot, GLIDE_POT_ADC_LOW, GLIDE_POT_MAPPING_CUBIC);
    assert(pot.time_ms == 0);
}
static void test_filter_and_sources(void)
{
    glide_time_control_t state;
    glide_time_control_init(&state);
    assert(!state.initialized && state.time_ms == 0);
    assert(glide_time_control_select(&state, 1, 500) == 0);
    glide_time_control_sample(&state, 1000, 0);
    assert(state.initialized && state.filtered_raw == 1000.0f);
    glide_time_control_sample(&state, 2000, 0);
    assert(state.filtered_raw == 1100.0f);
    assert(state.time_ms == glide_time_control_map(1100, 0));
    assert(glide_time_control_select(&state, 0, 1234) == 1234);
    assert(glide_time_control_select(&state, 1, 1234) == state.time_ms);
    assert(glide_time_control_select(&state, 2, 1234) == 1234);
    assert(glide_time_control_select(&state, UINT32_MAX, UINT32_MAX) == 5000);
    glide_time_control_init(&state);
    glide_time_control_sample(&state, UINT16_MAX, 0);
    assert(state.filtered_raw == 4095 && state.time_ms == 5000);
    glide_time_control_sample(&state, GLIDE_POT_ADC_LOW, GLIDE_POT_MAPPING_LINEAR);
    assert(state.time_ms == 0);
    for (uint16_t raw = GLIDE_POT_ADC_LOW - 3; raw <= GLIDE_POT_ADC_LOW; ++raw) {
        glide_time_control_sample(&state, raw, GLIDE_POT_MAPPING_LINEAR);
        assert(state.time_ms == 0);
    }
    for (int i = 0; i < 100; ++i) {
        glide_time_control_sample(&state, 4095, 0);
    }
    assert(state.time_ms == 5000);
}
static void test_glide_latching(void)
{
    const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};
    glide_time_control_t pot;
    glide_t glide;
    uint32_t ram_ms = 1000;
    glide_time_control_init(&pot);
    glide_time_control_sample(&pot, 4095, 0);
    glide_init(&glide, &config);
    (void)glide_select(&glide, 60, false, 1, ram_ms, 0, 0, 8192, 0);
    (void)glide_select(&glide, 72, true, 1,
        glide_time_control_select(&pot, 0, ram_ms), 0, 0, 8192, 1000);
    assert(glide.duration_us == 1000000);
    assert(glide_time_control_select(&pot, 1, ram_ms) == 5000);
    assert(glide_update(&glide, 8192, 501000, true).code == 2500);
    assert(glide.duration_us == 1000000); /* POTへ切替えても進行中は保持。 */
    (void)glide_select(&glide, 60, true, 1,
        glide_time_control_select(&pot, 1, ram_ms), 0, 0, 8192, 501000);
    assert(glide.duration_us == 5000000);
    glide_time_control_sample(&pot, 0, 0);
    assert(glide.duration_us == 5000000); /* ノブ変更も既存移動に適用しない。 */
    (void)glide_select(&glide, 72, true, 1,
        glide_time_control_select(&pot, 0, ram_ms), 1, 0, 8192, 502000);
    assert(glide.duration_us == 500000); /* 0.5Vを1000ms/octで移動。 */
    assert(ram_ms == 1000);
    glide_time_control_init(&pot);
    glide_time_control_sample(&pot, 0, 0);
    (void)glide_select(&glide, 60, true, 1,
        glide_time_control_select(&pot, 1, ram_ms), 0, 0, 8192, 503000);
    assert(!glide.moving && glide.last_code == 2000);
}
int main(void)
{
    test_mapping();
    test_quadratic_mapping();
    test_mapping_change_latching();
    test_filter_and_sources();
    test_glide_latching();
    puts("glide_time_control_test passed");
    return 0;
}
