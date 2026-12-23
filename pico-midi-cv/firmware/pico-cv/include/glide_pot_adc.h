/* Glide/AUX POTの単発変換を待機せず取得する。 */
#ifndef GLIDE_POT_ADC_H
#define GLIDE_POT_ADC_H
#include <stdint.h>

typedef enum { POT_ADC_NONE, POT_ADC_GLIDE, POT_ADC_AUX } pot_adc_sample_t;

/* ADCを初期化し、Glideの変換を開始する。 */
void glide_pot_adc_init(uint64_t now_us);
/* 約5 msごとに両POTを取得する。切替直後のサンプルは破棄する。 */
pot_adc_sample_t glide_pot_adc_poll(uint64_t now_us, uint16_t *raw);
#endif
