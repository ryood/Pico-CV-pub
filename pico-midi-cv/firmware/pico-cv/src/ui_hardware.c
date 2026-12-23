/* 既存MIDI/DAC/Gateのピンに触れず、UI入力とOLED I2C1だけを扱う。 */
#include "ui_hardware.h"
#include "board_config.h"
#include "hardware/i2c.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

static uint64_t oled_write_started_us;
static ui_input_t *encoder_input;
static int8_t encoder_events[16];
static unsigned encoder_read, encoder_write;

static uint8_t encoder(void)
{
    uint32_t pins = gpio_get_all();
    return (uint8_t)(((pins >> UI_ENCODER_A_PIN) & 1u) * 2u |
                     ((pins >> UI_ENCODER_B_PIN) & 1u));
}

static void encoder_irq(uint gpio, uint32_t events)
{
    (void)gpio;
    (void)events;
    int rotation = ui_encoder_sample(encoder_input, encoder());
    unsigned next = (encoder_write + 1u) % (sizeof(encoder_events) / sizeof(encoder_events[0]));
    /* 端で反転しても向きが相殺されないよう、クリックを発生順に渡す。 */
    if (rotation && next != encoder_read) {
        encoder_events[encoder_write] = (int8_t)rotation;
        encoder_write = next;
    }
}

void ui_hardware_init(ui_input_t *input, ui_oled_t *oled)
{
    const unsigned pins[] = {UI_ENCODER_A_PIN, UI_ENCODER_B_PIN,
        UI_ENTER_PIN, UI_BACK_PIN, UI_SW_A_PIN, UI_SW_B_PIN, UI_SW_AUX_PIN};
    for (unsigned i = 0; i < sizeof(pins) / sizeof(pins[0]); ++i) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        if (i < 2) gpio_disable_pulls(pins[i]); /* Encoderは外付け抵抗を使う。 */
        else gpio_pull_up(pins[i]);
    }
    i2c_init(UI_I2C_INSTANCE, UI_I2C_BAUD);
    i2c_hw_t *i2c = i2c_get_hw(UI_I2C_INSTANCE);
    i2c->enable = 0;
    i2c->tar = UI_OLED_ADDRESS;
    i2c->enable = I2C_IC_ENABLE_ENABLE_BITS;
    gpio_set_function(UI_I2C_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(UI_I2C_SCL_PIN, GPIO_FUNC_I2C);
    /* モジュール/外付けの3.3Vプルアップを使い、内部抵抗に依存しない。 */
    gpio_disable_pulls(UI_I2C_SDA_PIN);
    gpio_disable_pulls(UI_I2C_SCL_PIN);
    ui_input_init(input, encoder(), gpio_get(UI_ENTER_PIN), gpio_get(UI_BACK_PIN),
                  gpio_get(UI_SW_A_PIN), gpio_get(UI_SW_B_PIN), time_us_64());
    bool aux_high = gpio_get(UI_SW_AUX_PIN);
    input->sw_aux = (ui_contact_t){aux_high, aux_high, time_us_64()};
    encoder_input = input;
    uint32_t edges = GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL;
    gpio_set_irq_enabled_with_callback(UI_ENCODER_A_PIN, edges, true, encoder_irq);
    gpio_set_irq_enabled(UI_ENCODER_B_PIN, edges, true);
    ui_oled_init(oled);
}

ui_event_t ui_hardware_input(ui_input_t *input, uint64_t now_us)
{
    ui_event_t event = ui_buttons_poll(input, gpio_get(UI_ENTER_PIN),
        gpio_get(UI_BACK_PIN), gpio_get(UI_SW_A_PIN), gpio_get(UI_SW_B_PIN), now_us);
    event.arp_pressed = ui_aux_pressed(input, gpio_get(UI_SW_AUX_PIN), now_us);
    uint32_t irq_state = save_and_disable_interrupts();
    if (encoder_read != encoder_write) {
        event.rotation = encoder_events[encoder_read];
        encoder_read = (encoder_read + 1u) % (sizeof(encoder_events) / sizeof(encoder_events[0]));
    }
    restore_interrupts(irq_state);
    return event;
}

static ui_oled_write_t write_i2c(const uint8_t *data, size_t length, void *context)
{
    uint64_t now_us = *(const uint64_t *)context;
    i2c_hw_t *i2c = i2c_get_hw(UI_I2C_INSTANCE);
    if (data) {
        /* 制御byteを含む最大16byteをFIFOに積み、完了を待たずに戻る。 */
        (void)i2c->clr_intr;
        oled_write_started_us = now_us;
        for (size_t i = 0; i < length; ++i) {
            i2c->data_cmd = data[i] | (i + 1 == length ? I2C_IC_DATA_CMD_STOP_BITS : 0);
        }
        return UI_OLED_WRITE_PENDING;
    }

    uint32_t status = i2c->raw_intr_stat;
    if (status & I2C_IC_RAW_INTR_STAT_TX_ABRT_BITS) {
        (void)i2c->clr_tx_abrt;
        return UI_OLED_WRITE_FAILED;
    }
    if (status & I2C_IC_RAW_INTR_STAT_STOP_DET_BITS) {
        (void)i2c->clr_stop_det;
        return UI_OLED_WRITE_DONE;
    }
    if (now_us - oled_write_started_us >= UI_OLED_TIMEOUT_US) {
        i2c->enable = 0;
        return UI_OLED_WRITE_FAILED;
    }
    return UI_OLED_WRITE_PENDING;
}

void ui_hardware_display(ui_oled_t *oled, uint64_t now_us)
{
    ui_oled_poll(oled, now_us, write_i2c, &now_us);
}
