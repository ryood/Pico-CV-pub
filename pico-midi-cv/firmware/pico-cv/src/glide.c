/* 絶対経過時刻から基準音程を形状に沿って補間し、Bend・飽和・量子化を適用する。 */
#include "glide.h"

static glide_output_t render(glide_t *state, float base, uint16_t bend)
{
    float voltage = pitch_cv_limit_voltage(&state->config,
        base + pitch_cv_bend_voltage(&state->config, bend));
    glide_output_t out;
    out.code = pitch_cv_voltage_to_dac_code(voltage);
    out.changed = out.code != state->last_code;
    state->last_code = out.code;
    return out;
}

/* 更新期限の加算だけを飽和させ、64bit時刻の末尾でも巻き戻さない。 */
static uint64_t next_update(uint64_t now_us)
{
    return now_us > UINT64_MAX - GLIDE_UPDATE_US ?
        UINT64_MAX : now_us + GLIDE_UPDATE_US;
}

void glide_init(glide_t *state, const pitch_cv_config_t *config)
{
    *state = (glide_t){0};
    state->config = *config;
}

glide_output_t glide_select(glide_t *state, uint8_t note, bool overlap,
                            uint32_t mode, uint32_t time_ms, uint32_t rate_mode,
                            uint32_t curve, uint16_t bend, uint64_t now_us)
{
    bool enabled = mode == GLIDE_ALWAYS ||
        (mode == GLIDE_LEGATO_ONLY && overlap);
    if (time_ms > GLIDE_MAX_MS) {
        time_ms = GLIDE_MAX_MS;
    }
    /* RAM設定は選択時にだけ固定し、速度一定では直線を使う。 */
    state->curve = rate_mode != GLIDE_RATE_CONSTANT &&
        curve <= GLIDE_CURVE_SLOW_START ? curve : GLIDE_CURVE_LINEAR;
    state->target_voltage = pitch_cv_note_voltage(&state->config, note);
    state->moving = state->has_note && enabled && time_ms != 0;
    state->has_note = true;
    state->last_note = note;
    state->active = true;
    state->start_us = now_us;
    state->duration_us = (uint64_t)time_ms * 1000u;
    state->next_update_us = next_update(now_us);
    /* 飽和前の内部値ではなく、送信済みの量子化値を出発点にする。 */
    state->start_voltage = pitch_cv_dac_code_to_voltage(state->last_code) -
        pitch_cv_bend_voltage(&state->config, bend);
    if (rate_mode == GLIDE_RATE_CONSTANT) {
        double distance = (double)state->target_voltage - state->start_voltage;
        double duration;
        if (distance < 0.0) {
            distance = -distance;
        }
        /* msへ丸めず、最も近いusへ丸める。非ゼロ距離は最低1us。 */
        duration = distance * (double)time_ms * 1000.0 + 0.5;
        state->duration_us = duration >= (double)UINT64_MAX ?
            UINT64_MAX : (uint64_t)duration;
        if (distance > 0.0 && time_ms != 0 && state->duration_us == 0) {
            state->duration_us = 1;
        }
    }
    state->moving = state->moving && state->duration_us != 0 &&
        state->start_voltage != state->target_voltage;
    if (!state->moving) {
        return render(state, state->target_voltage, bend);
    }
    return render(state, state->start_voltage, bend);
}

glide_output_t glide_update(glide_t *state, uint16_t bend, uint64_t now_us,
                            bool force)
{
    glide_output_t unchanged = {false, state->last_code};
    uint64_t elapsed = now_us >= state->start_us ?
        now_us - state->start_us : 0;
    float base = state->target_voltage;
    if (!state->has_note) {
        return unchanged;
    }
    if (!state->active) {
        /* 全解除後はBendイベントだけを反映し、停止基準は固定する。 */
        return force ? render(state, state->stopped_voltage, bend) : unchanged;
    }
    if (state->moving) {
        if (elapsed >= state->duration_us) {
            state->moving = false;
        } else {
            if (!force && now_us < state->next_update_us) {
                return unchanged;
            }
            double t = (double)elapsed / (double)state->duration_us;
            double fraction;
            if (t < 0.0) t = 0.0;
            if (t > 1.0) t = 1.0;
            fraction = t;
            if (state->curve == GLIDE_CURVE_FAST_START) {
                fraction = 1.0 - (1.0 - t) * (1.0 - t);
            } else if (state->curve == GLIDE_CURVE_SLOW_START) {
                fraction = t * t;
            }
            base = (float)((double)state->start_voltage +
                ((double)state->target_voltage - state->start_voltage) *
                fraction);
            /* 浮動小数点の丸めでも区間外へ出ないよう、両端で制限する。 */
            if (state->start_voltage < state->target_voltage) {
                if (base < state->start_voltage) base = state->start_voltage;
                if (base > state->target_voltage) base = state->target_voltage;
            } else {
                if (base > state->start_voltage) base = state->start_voltage;
                if (base < state->target_voltage) base = state->target_voltage;
            }
        }
    } else if (!force) {
        return unchanged;
    }
    state->next_update_us = next_update(now_us);
    return render(state, base, bend);
}

glide_output_t glide_finish(glide_t *state, uint16_t bend)
{
    if (!state->moving) return (glide_output_t){false, state->last_code};
    state->moving = false;
    return render(state, state->target_voltage, bend);
}

void glide_stop(glide_t *state, uint16_t bend)
{
    if (!state->active) {
        return; /* 再度CC123や未保持Offで基準を作成・再固定しない。 */
    }
    state->moving = false;
    state->active = false;
    state->stopped_voltage = pitch_cv_dac_code_to_voltage(state->last_code) -
        pitch_cv_bend_voltage(&state->config, bend);
}
