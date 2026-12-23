/* ADC取得から独立したPOTの平滑化・端点処理・入力源選択。 */
#include "glide_time_control.h"
#include "glide.h"
void glide_time_control_init(glide_time_control_t *state)
{
    state->initialized = false;
    state->filtered_raw = 0.0f;
    state->time_ms = 0u;
}
float glide_time_control_position(float filtered_raw)
{
    /* NaNを含む不正な下端入力も0へ戻し、正規化値の範囲を保つ。 */
    if (!(filtered_raw > (float)GLIDE_POT_ADC_LOW)) {
        return 0.0f;
    }
    if (filtered_raw >= (float)GLIDE_POT_ADC_HIGH) {
        return 1.0f;
    }
    return (filtered_raw - (float)GLIDE_POT_ADC_LOW) /
        (float)(GLIDE_POT_ADC_HIGH - GLIDE_POT_ADC_LOW);
}

uint32_t glide_time_control_map(float filtered_raw, uint32_t mapping)
{
    float x = glide_time_control_position(filtered_raw);
    if (mapping == GLIDE_POT_MAPPING_QUADRATIC) {
        x *= x;
    } else if (mapping == GLIDE_POT_MAPPING_CUBIC) {
        x = x * x * x;
    }
    return (uint32_t)((float)GLIDE_MAX_MS * x + 0.5f);
}
void glide_time_control_sample(glide_time_control_t *state, uint16_t raw,
                               uint32_t mapping)
{
    float sample = (float)(raw > GLIDE_POT_ADC_MAX ? GLIDE_POT_ADC_MAX : raw);
    /* 左端に達したサンプルは、直前の大きな値を平滑化で引きずらない。 */
    if (!state->initialized || sample <= (float)GLIDE_POT_ADC_LOW) {
        state->filtered_raw = sample;
        state->initialized = true;
    } else {
        state->filtered_raw += 0.1f * (sample - state->filtered_raw);
    }
    glide_time_control_refresh(state, mapping);
}
void glide_time_control_refresh(glide_time_control_t *state, uint32_t mapping)
{
    state->time_ms = state->initialized ?
        glide_time_control_map(state->filtered_raw, mapping) : 0u;
}
uint32_t glide_time_control_select(const glide_time_control_t *state,
                                  uint32_t source, uint32_t ram_ms)
{
    if (source == GLIDE_TIME_SOURCE_POT) {
        return state->time_ms;
    }
    return ram_ms > GLIDE_MAX_MS ? GLIDE_MAX_MS : ram_ms;
}
