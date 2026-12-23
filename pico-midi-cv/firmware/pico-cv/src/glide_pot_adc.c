/* GlideとAUXのPOTを1つのADCで順に取得する。 */
#include "glide_pot_adc.h"
#include "board_config.h"
#include "hardware/adc.h"

#define POT_SAMPLE_US 5000u
#define ADC_SETTLE_US 10u

typedef enum { ADC_IDLE, ADC_DISCARD, ADC_SETTLE, ADC_SAMPLE } adc_phase_t;
static adc_phase_t phase;
static pot_adc_sample_t channel;
static uint64_t frame_us, settle_us;

static void begin(pot_adc_sample_t pot)
{
    channel = pot;
    adc_select_input(pot == POT_ADC_GLIDE ? GLIDE_POT_ADC_CHANNEL : AUX_POT_ADC_CHANNEL);
    phase = ADC_DISCARD;
    hw_set_bits(&adc_hw->cs, ADC_CS_START_ONCE_BITS);
}

void glide_pot_adc_init(uint64_t now_us)
{
    adc_init();
    adc_gpio_init(GLIDE_POT_ADC_PIN);
    adc_gpio_init(AUX_POT_ADC_PIN);
    frame_us = now_us;
    begin(POT_ADC_GLIDE);
}

pot_adc_sample_t glide_pot_adc_poll(uint64_t now_us, uint16_t *raw)
{
    switch (phase) {
    case ADC_IDLE:
        if (now_us - frame_us >= POT_SAMPLE_US) {
            frame_us = now_us;
            begin(POT_ADC_GLIDE);
        }
        break;
    case ADC_DISCARD:
        if (adc_hw->cs & ADC_CS_READY_BITS) {
            (void)adc_hw->result;
            settle_us = now_us;
            phase = ADC_SETTLE;
        }
        break;
    case ADC_SETTLE:
        if (now_us - settle_us >= ADC_SETTLE_US) {
            hw_set_bits(&adc_hw->cs, ADC_CS_START_ONCE_BITS);
            phase = ADC_SAMPLE;
        }
        break;
    case ADC_SAMPLE:
        if (adc_hw->cs & ADC_CS_READY_BITS) {
            *raw = (uint16_t)adc_hw->result;
            if (channel == POT_ADC_GLIDE) {
                begin(POT_ADC_AUX);
                return POT_ADC_GLIDE;
            }
            phase = ADC_IDLE;
            return POT_ADC_AUX;
        }
        break;
    }
    return POT_ADC_NONE;
}
