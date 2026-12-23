/* MIDI音程・Bendの計算とProto-A DACの飽和・量子化を行う。 */
#include <stddef.h>

#include "pitch_cv.h"

#define PITCH_CV_DAC_REFERENCE_VOLTAGE 4.096f
#define PITCH_CV_DAC_CODE_COUNT 4096.0f
#define PITCH_CV_DAC_MAX_CODE 4095u

static float pitch_cv_calculate_bend_semitones(
    const pitch_cv_config_t *config, uint16_t pitch_bend)
{
    float normalized;

    if (pitch_bend >= 8192u) {
        normalized = (float)(pitch_bend - 8192u) / 8191.0f;
    } else {
        normalized = (float)((int32_t)pitch_bend - 8192) / 8192.0f;
    }

    return normalized * config->bend_range_semitones;
}

float pitch_cv_note_voltage(const pitch_cv_config_t *config, uint8_t midi_note)
{
    return config == NULL ? 0.0f :
        (float)((int32_t)midi_note - config->base_note) / 12.0f;
}

float pitch_cv_bend_voltage(const pitch_cv_config_t *config, uint16_t pitch_bend)
{
    if (config == NULL) {
        return 0.0f;
    }
    if (pitch_bend > 16383u) {
        pitch_bend = 16383u;
    }

    return pitch_cv_calculate_bend_semitones(config, pitch_bend) / 12.0f;
}

float pitch_cv_limit_voltage(const pitch_cv_config_t *config, float voltage)
{
    if (config == NULL) {
        return 0.0f;
    }
    if (voltage < config->min_voltage) {
        return config->min_voltage;
    }

    if (voltage > config->max_voltage) {
        return config->max_voltage;
    }

    return voltage;
}

float pitch_cv_calculate_voltage(const pitch_cv_config_t *config,
                                 uint8_t midi_note, uint16_t pitch_bend)
{
    return pitch_cv_limit_voltage(config,
        pitch_cv_note_voltage(config, midi_note) +
        pitch_cv_bend_voltage(config, pitch_bend));
}

float pitch_cv_dac_code_to_voltage(uint16_t code)
{
    if (code > PITCH_CV_DAC_MAX_CODE) {
        code = PITCH_CV_DAC_MAX_CODE;
    }
    return (float)code *
        (PITCH_CV_DAC_REFERENCE_VOLTAGE / PITCH_CV_DAC_CODE_COUNT);
}

uint16_t pitch_cv_voltage_to_dac_code(float voltage)
{
    float scaled_code;
    uint16_t dac_code;

    if (voltage <= 0.0f) {
        return 0;
    }

    if (voltage >= PITCH_CV_DAC_REFERENCE_VOLTAGE) {
        return PITCH_CV_DAC_MAX_CODE;
    }

    scaled_code = voltage *
                  (PITCH_CV_DAC_CODE_COUNT / PITCH_CV_DAC_REFERENCE_VOLTAGE);
    dac_code = (uint16_t)(scaled_code + 0.5f);

    if (dac_code > PITCH_CV_DAC_MAX_CODE) {
        return PITCH_CV_DAC_MAX_CODE;
    }

    return dac_code;
}
