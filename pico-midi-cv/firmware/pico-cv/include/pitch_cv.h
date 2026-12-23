/* MIDI音程・BendとProto-AのDAC codeを相互変換する。 */
#ifndef PITCH_CV_H
#define PITCH_CV_H

#include <stdint.h>

typedef struct {
    uint8_t base_note;
    float bend_range_semitones;
    float min_voltage;
    float max_voltage;
} pitch_cv_config_t;

/* Bendなしの基準電圧。飽和前なので負値・DAC上限超過も返す。 */
float pitch_cv_note_voltage(const pitch_cv_config_t *config, uint8_t midi_note);
/* 14bit範囲へ制限したBendの加算電圧。 */
float pitch_cv_bend_voltage(const pitch_cv_config_t *config, uint16_t pitch_bend);
/* 設定した出力範囲へ制限する。 */
float pitch_cv_limit_voltage(const pitch_cv_config_t *config, float voltage);
/* ノートとBendから設定範囲内の電圧を生成する。 */
float pitch_cv_calculate_voltage(const pitch_cv_config_t *config,
                                 uint8_t midi_note, uint16_t pitch_bend);
/* 公称VREF=4.096Vで量子化し、0～4095へ飽和する。 */
uint16_t pitch_cv_voltage_to_dac_code(float voltage);
/* 最後のDAC codeから公称出力電圧を求める。実測校正ではない。 */
float pitch_cv_dac_code_to_voltage(uint16_t code);

#endif
