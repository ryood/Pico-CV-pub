/* POTのADC値を平滑化し、Glide調整時間へ換算するHardware非依存処理。 */
#ifndef GLIDE_TIME_CONTROL_H
#define GLIDE_TIME_CONTROL_H
#include <stdbool.h>
#include <stdint.h>
#define GLIDE_TIME_SOURCE_RAM 0u
#define GLIDE_TIME_SOURCE_POT 1u
#define GLIDE_POT_MAPPING_LINEAR 0u
#define GLIDE_POT_MAPPING_QUADRATIC 1u
#define GLIDE_POT_MAPPING_CUBIC 2u
#define GLIDE_POT_ADC_MAX 4095u
#define GLIDE_POT_ADC_LOW 41u
#define GLIDE_POT_ADC_HIGH 4054u
typedef struct {
    bool initialized;
    float filtered_raw;
    uint32_t time_ms;
} glide_time_control_t;
/* 初回サンプルまではPOT時間0。RAM値はこの状態とは独立して保持する。 */
void glide_time_control_init(glide_time_control_t *state);
/* rawは12bitへ制限。初回は直接初期化、以後alpha=0.1のIIRで平滑化。 */
void glide_time_control_sample(glide_time_control_t *state, uint16_t raw, uint32_t mapping);
/* 平滑化済みADC値を端点領域付きで0～1に正規化する。 */
float glide_time_control_position(float filtered_raw);
/* 正規化位置を1次／2次／3次で0～5000へ換算する。
 * 不明なmappingは線形。非負値の四捨五入で整数化する。
 */
uint32_t glide_time_control_map(float filtered_raw, uint32_t mapping);
/* 平滑化状態を変更せず候補時間だけ再計算。初回サンプル前は0。 */
void glide_time_control_refresh(glide_time_control_t *state, uint32_t mapping);
/* source=1のみPOT、その他はRAM。RAM値も0～5000へ制限する。
 * 音程切替時に返値をglide_selectへ渡し、移動中は再設定しない。
 */
uint32_t glide_time_control_select(const glide_time_control_t *state,
                                  uint32_t source, uint32_t ram_ms);
#endif
