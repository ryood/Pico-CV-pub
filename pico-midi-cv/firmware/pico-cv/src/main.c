/* MIDI・物理UI・RAM設定をCV・Gate出力とLED表示へ反映する。 */
#include "arp.h"
#include "board_config.h"
#include "glide_time_control.h"
#include "glide_pot_adc.h"
#include "mcp4922.h"
#include "midi_parser.h"
#include "midi_control.h"
#include "note_manager.h"
#include "note_playback.h"
#include "pico/stdlib.h"
#include "pitch_cv.h"
#include "settings_flash.h"
#include "preset_flash.h"
#include "preset_playback.h"
#include "ui_hardware.h"
#include "tusb.h"
#include "device/dcd.h"
#include "hardware/sync.h"
#include "midi_input.h"
#include "midi_loop.h"
#ifdef PICO_CV_CDC_DIAGNOSTICS
#include <inttypes.h>
#include <stdio.h>
#endif
#include "usb_midi_packet.h"

_Static_assert(TUSB_VERSION_NUMBER == 1800, "TinyUSB 0.18.0 is required");

#define MIDI_NOTE_LED_DURATION_US 50000u

static const pitch_cv_config_t pitch_cv_config = {
    .base_note = 36,
    .bend_range_semitones = 2.0f,
    .min_voltage = 0.0f,
    .max_voltage = 5.0f,
};

/* UI確定値とデバッガが共用するRAM設定。通常ループで検証・適用する。 */
volatile uint32_t experiment_bend_range = 2u;
volatile uint32_t experiment_midi_channel = 1u;
volatile uint32_t experiment_assign_source = ASSIGN_CC1;
volatile uint32_t experiment_assign_cc = 1u;
static uint32_t assign_smooth_setting = ASSIGN_IIR_OFF;
static midi_input_source_t midi_input_setting = MIDI_INPUT_MERGE;
static midi_control_t midi_control;
static midi_input_t midi_input;
static uint16_t last_assign_code;
static arp_t arp;
static ui_t ui;
static bool midi_stopped_this_iteration;

static void write_assign_output(void)
{
    uint16_t code = midi_control_assign_with_accent(&midi_control, ui.home_arp.accent_mode,
        ui.home_arp.accent_level, arp.enabled && arp.running, arp.accent);
    if (code != last_assign_code) {
        mcp4922_write(MCP4922_CHANNEL_B, code);
        last_assign_code = code;
    }
}

/* デバッガから変更するRAM設定。次の音程切替で読み取る。 */
volatile uint32_t experiment_gate_mode = NOTE_OUTPUT_LEGATO;
volatile uint32_t experiment_retrigger_low_us = 5000u;
volatile uint32_t experiment_glide_mode = GLIDE_LEGATO_ONLY;
volatile uint32_t experiment_glide_rate_mode = GLIDE_TIME_CONSTANT;
volatile uint32_t experiment_glide_curve = UI_DEFAULT_GLIDE_CURVE;
volatile uint32_t experiment_glide_time_ms = 500u;
volatile uint32_t experiment_glide_pot_mapping = UI_DEFAULT_POT_MAPPING;
volatile uint32_t experiment_glide_time_source = GLIDE_TIME_SOURCE_POT;
/* 観測専用。実効時間は次の音程切替で渡す候補値で、進行中の時間ではない。 */
volatile uint32_t experiment_glide_pot_raw = 0u;
volatile float experiment_glide_pot_filtered_raw = 0.0f;
volatile uint32_t experiment_glide_pot_time_ms = 0u;
volatile uint32_t experiment_glide_effective_time_ms = 500u;
static glide_time_control_t glide_time_control;
static note_output_t note_output;
static int32_t tempo_pot_q8 = -1;
static ui_input_t ui_input;
static ui_oled_t ui_oled;
static uint64_t panic_until_us;
static uint64_t note_led_off_at_us;
static int last_note_on = -1;

#define UI_IDLE_FRAME_US 100000u

static ui_edit_blink_t edit_blink;
static uint32_t glide_bar_setting = UI_GLIDE_BAR_VALUE;

static void draw_ui(const ui_settings_t *settings, uint32_t time_value)
{
    char lines[UI_ROWS][UI_COLS];
    ui_render(&ui, settings, experiment_gate_mode == NOTE_OUTPUT_LEGATO,
              time_value, last_note_on, midi_control.mod_value, lines);
    bool home_visible = ui_home_visible(&ui);
    unsigned body_rows = home_visible ? ui_home_row_count(&ui) : 3;
    unsigned offset = home_visible ? ui.home_px : 0;
    unsigned first, end;
    ui_home_selection_columns(&ui, lines, &first, &end);
    ui_oled_screen_columns(&ui_oled, lines, body_rows, offset, ui_highlight_row(&ui, &edit_blink),
                          !home_visible, first, end, ui_home_arp_badge(&ui));
    unsigned bar_value;
    float position = glide_time_control_position(glide_time_control.filtered_raw);
    if (ui_home_glide_bar(&ui, settings->glide_bar, position, &bar_value))
        ui_oled_bar(&ui_oled, bar_value, GLIDE_MAX_MS);
}

static ui_settings_t read_settings(void)
{
    return ui_settings_validate((ui_settings_t){
        {experiment_bend_range, experiment_midi_channel,
         experiment_assign_source, experiment_assign_cc},
        experiment_glide_mode, experiment_glide_rate_mode, experiment_glide_curve,
        experiment_retrigger_low_us, experiment_glide_pot_mapping, assign_smooth_setting,
        midi_input_setting, glide_bar_setting});
}

static void store_settings(ui_settings_t s)
{
    experiment_bend_range = s.midi.bend_range;
    experiment_midi_channel = s.midi.channel;
    experiment_assign_source = s.midi.assign_source;
    experiment_assign_cc = s.midi.assign_cc;
    experiment_glide_mode = s.glide_mode;
    experiment_glide_rate_mode = s.rate_mode;
    experiment_glide_curve = s.curve;
    experiment_retrigger_low_us = s.retrigger_us;
    experiment_glide_pot_mapping = s.pot_mapping;
    assign_smooth_setting = s.assign_smooth;
    midi_input_setting = s.midi_input;
    glide_bar_setting = s.glide_bar;
}

static void write_pitch_output(glide_output_t output)
{
    if (output.changed) {
        mcp4922_write(MCP4922_CHANNEL_A, output.code);
    }
}

static void apply_note_action(note_output_action_t action,
                              uint16_t current_pitch_bend, bool overlap)
{
    /* Retriggerは先にGateを下げ、Pitch更新後に期限まで待つ。 */
    if (action.gate_changed && !action.gate_high) {
        gpio_put(GATE_OUTPUT_PIN, 0);
    }
    if (action.pitch_changed) {
        uint32_t rate_mode = experiment_glide_rate_mode;
        uint32_t curve = experiment_glide_curve;
        ui_glide_preview(&ui, &rate_mode, &curve);
        glide_time_control_refresh(&glide_time_control, experiment_glide_pot_mapping);
        uint32_t time_ms = glide_time_control_select(&glide_time_control,
            experiment_glide_time_source, experiment_glide_time_ms);
        if (arp.enabled) {
            write_pitch_output(note_output_select_arp_pitch(&note_output, action.note,
                action.slide ? GLIDE_ALWAYS : ui_arp_glide_mode(&ui, experiment_glide_mode),
                time_ms, rate_mode,
                curve, current_pitch_bend, time_us_64()));
        } else {
            write_pitch_output(note_output_select_pitch(&note_output, action.note, overlap,
                experiment_glide_mode, time_ms, rate_mode, curve, current_pitch_bend, time_us_64()));
        }
    }
    if (action.gate_changed && action.gate_high) {
        /* 周期更新前でも、Gate立ち上げ時刻の音程を先にDACへ反映する。 */
        write_pitch_output(note_output_update_pitch(&note_output, current_pitch_bend,
                                        time_us_64(), true));
        gpio_put(GATE_OUTPUT_PIN, 1);
    }
}

static void apply_performance_action(note_output_action_t action, bool overlap);

static void process_note_off(midi_input_source_t origin, uint8_t note, uint16_t current_pitch_bend)
{
    note_output_action_t action = arp.enabled ?
        arp_note_off_from(origin, &arp, &note_output, note, current_pitch_bend) :
        note_playback_off_from(origin, &note_output, note, current_pitch_bend);
    apply_performance_action(action, true);
}

static void process_note_on(midi_input_source_t origin, uint8_t note)
{
    panic_until_us = 0;
    last_note_on = note;
    if (arp.enabled) {
        apply_performance_action(arp_note_on_from(origin, &arp, &note_output, note, time_us_64()), false);
        return;
    }
    bool overlap = note_manager_has_active_notes();
    apply_performance_action(note_playback_on_from(origin, &note_output, note, experiment_gate_mode,
                                     experiment_retrigger_low_us, time_us_64()), overlap);
}

static void apply_ui_arp_settings(void)
{
    arp_set_pattern(&arp, ui.home_arp.pattern);
    arp_set_rate(&arp, ui.home_arp.rate);
    arp_set_octaves(&arp, ui.home_arp.octaves);
    arp_set_gate_length(&arp, ui.home_arp.gate_length);
    arp_set_rhythm(&arp, ui.home_arp.rhythm);
    arp_set_mode(&arp, ui.home_arp.mode);
    arp_set_chord(&arp, ui.home_arp.chord);
    arp_set_diatonic(&arp, ui.home_arp.diatonic);
}

static void interrupt_arp_edit(void)
{
    if (ui_cancel_arp_edit(&ui)) apply_ui_arp_settings();
    ui_cancel_preset(&ui);
    ui.home_arp.hold = arp.hold;
}

static bool sync_merge_bend(void)
{
    if (midi_input.source != MIDI_INPUT_MERGE) return false;
    midi_input_source_t owner;
    if (arp.enabled) {
        if (!arp.note_started) return false;
        owner = arp.voice_origin;
    } else {
        uint8_t note;
        if (!note_manager_current_note(&note) || !note_manager_origin(note, &owner)) return false;
    }
    uint16_t bend = midi_control.port_bend[owner];
    if (bend == midi_control.bend) return false;
    midi_control.bend = bend;
    return true;
}

static void apply_performance_action(note_output_action_t action, bool overlap)
{
    bool bend_changed = sync_merge_bend();
    apply_note_action(action, midi_control.bend, overlap);
    if (bend_changed && !action.pitch_changed && note_output_is_playing(&note_output))
        write_pitch_output(note_output_update_pitch(&note_output, midi_control.bend, time_us_64(), true));
}

static void release_merge_source(midi_input_source_t origin)
{
    midi_stopped_this_iteration = true;
    uint16_t bend = midi_control.bend;
    note_output_action_t action = arp.enabled ? arp_release_source(&arp, &note_output, origin, bend) :
        note_playback_release_source(&note_output, origin, bend);
    midi_control_release_source(&midi_control, origin);
    apply_performance_action(action, true);
    interrupt_arp_edit();
    write_assign_output();
}

static void process_midi_event(midi_input_source_t origin, const midi_event_t *event,
                               uint16_t *current_pitch_bend)
{
    switch (event->type) {
    case MIDI_EVENT_NOTE_OFF:
        process_note_off(origin, event->data1, *current_pitch_bend);
        break;

    case MIDI_EVENT_NOTE_ON:
        if (event->data2 == 0) {
            process_note_off(origin, event->data1, *current_pitch_bend);
        } else {
            /* 点灯中のNote Onでも、今回の受信から消灯期限を設定し直す。 */
            note_led_off_at_us = time_us_64() + MIDI_NOTE_LED_DURATION_US;
            gpio_put(UI_LED_A_PIN, 1);
            process_note_on(origin, event->data1);
        }
        break;

    case MIDI_EVENT_CONTROL_CHANGE:
        if (midi_input.source == MIDI_INPUT_MERGE && (event->data1 == 120 || event->data1 == 123)) {
            release_merge_source(origin);
            break;
        }
        note_output_action_t stop;
        if (midi_control_all_sound_off(&midi_control, event, &note_output, &stop)) {
            midi_stopped_this_iteration = true;
            arp_cancel(&arp);
            apply_note_action(stop, *current_pitch_bend, false);
            interrupt_arp_edit();
            panic_until_us = time_us_64() + 1500000u;
        } else if (event->data1 == 123) {
            midi_stopped_this_iteration = true;
            arp_cancel(&arp);
            /* All Notes OffでもPitch CVとPitch Bendは保持する。 */
            apply_note_action(note_playback_clear(&note_output, *current_pitch_bend),
                              *current_pitch_bend, false);
            interrupt_arp_edit();
        }
        break;

    case MIDI_EVENT_PITCH_BEND:
        if (midi_input.source == MIDI_INPUT_MERGE && !sync_merge_bend()) break;
        /* Gate・押下数では判定しない。起動前／保持中／停止後はGlideが区別する。 */
        write_pitch_output(note_output_update_pitch(&note_output, *current_pitch_bend,
                                        time_us_64(), true));
        break;

    case MIDI_EVENT_NONE:
    case MIDI_EVENT_CLOCK:
    case MIDI_EVENT_START:
    case MIDI_EVENT_CONTINUE:
    case MIDI_EVENT_STOP:
    default:
        break;
    }
}

static void apply_midi_event(midi_input_source_t origin, const midi_event_t *event)
{
    if (midi_event_is_realtime(event->type)) {
        if (!arp.enabled || arp.clock_source != ARP_CLOCK_EXTERNAL) return;
        uint64_t now_us = time_us_64();
        if (midi_input.source == MIDI_INPUT_MERGE &&
            !arp_route_realtime(&arp, origin, event->type, now_us)) return;
        bool was_running = arp.running;
        note_output_action_t action = {0};
        switch (event->type) {
        case MIDI_EVENT_CLOCK:
            action = arp_receive_clock(&arp, &note_output, midi_control.bend, now_us);
            break;
        case MIDI_EVENT_START:
            action = arp_start_external(&arp, &note_output, midi_control.bend, now_us);
            break;
        case MIDI_EVENT_CONTINUE:
            arp_continue_external(&arp, now_us);
            break;
        case MIDI_EVENT_STOP:
            midi_stopped_this_iteration = true;
            ui_cancel_preset(&ui);
            action = arp_stop_external(&arp, &note_output, midi_control.bend);
            break;
        default:
            break;
        }
        apply_note_action(action, midi_control.bend, false);
        if (was_running != arp.running) write_assign_output();
        return;
    }
    bool accepted = midi_input.source == MIDI_INPUT_MERGE ?
        midi_control_receive_from(&midi_control, origin, event) : midi_control_receive(&midi_control, event);
    if (accepted) {
        process_midi_event(origin, event, &midi_control.bend);
        write_assign_output();
    }
}

static volatile bool usb_stop_requested;

#ifdef PICO_CV_CDC_DIAGNOSTICS
static uint32_t trs_rx, usb_rx, trs_discard, usb_discard, input_stops;

static void poll_cdc_diagnostics(uint64_t now_us)
{
    static uint64_t next_report_us;
    static char line[128];
    static uint32_t length, sent;
    if (!tud_cdc_connected()) {
        length = sent = 0;
        return;
    }
    if (sent == length && now_us >= next_report_us) {
        next_report_us = now_us + 1000000u;
        int result = snprintf(line, sizeof(line),
            "src=%s usb=%u/%u/%u rx=%" PRIu32 "/%" PRIu32
            " drop=%" PRIu32 "/%" PRIu32 " stop=%" PRIu32 "\r\n",
            midi_input.source == MIDI_INPUT_MERGE ? "MERGE" : midi_input.source == MIDI_INPUT_USB ? "USB" : "TRS",
            (unsigned)tud_mounted(), (unsigned)tud_suspended(), (unsigned)tud_ready(),
            trs_rx, usb_rx, trs_discard, usb_discard, input_stops);
        sent = 0;
        length = result > 0 && (size_t)result < sizeof(line) ? (uint32_t)result : 0;
    }
    uint32_t space = tud_cdc_write_available();
    uint32_t remaining = length - sent;
    uint32_t chunk = remaining < space ? remaining : space;
    if (chunk != 0) {
        sent += tud_cdc_write(line + sent, chunk);
        tud_cdc_write_flush();
    }
}
#endif

void tud_event_hook_cb(uint8_t rhport, uint32_t event_id, bool in_isr)
{
    (void)rhport;
    (void)in_isr;
    /* バスリセットはumount通知を伴わない。IRQでは停止要求だけを保持する。 */
    if (event_id == DCD_EVENT_BUS_RESET || event_id == DCD_EVENT_UNPLUGGED ||
        event_id == DCD_EVENT_SUSPEND) {
        usb_stop_requested = true;
    }
}

void tud_umount_cb(void)
{
    usb_stop_requested = true;
}

static void service_midi_input_stop(midi_parser_t *parser, midi_input_source_t requested)
{
    uint32_t irq_state = save_and_disable_interrupts();
    bool usb_lost = usb_stop_requested;
    usb_stop_requested = false;
    restore_interrupts(irq_state);

    if (midi_input_update(&midi_input, requested, usb_lost)) {
        midi_stopped_this_iteration = true;
#ifdef PICO_CV_CDC_DIAGNOSTICS
        ++input_stops;
#endif
        arp_cancel(&arp);
        apply_note_action(midi_control_stop_input(&midi_control, &note_output),
                          midi_control.bend, false);
        interrupt_arp_edit();
        write_assign_output();
        midi_parser_init(parser);
    } else if (usb_lost && midi_input.source == MIDI_INPUT_MERGE) {
        apply_note_action(arp_external_port_lost(&arp, &note_output, MIDI_INPUT_USB, midi_control.bend),
                          midi_control.bend, false);
        release_merge_source(MIDI_INPUT_USB);
    }
}

static bool midi_input_pending(void)
{
    if (midi_input.source == MIDI_INPUT_USB) {
        return tud_midi_available() != 0;
    }
    return uart_is_readable(MIDI_UART_INSTANCE) ||
        (midi_input.source == MIDI_INPUT_MERGE && tud_ready() && tud_midi_available() != 0);
}

static bool preset_access_allowed(void *context)
{
    const bool *panic = context;
    bool merge = midi_input.source == MIDI_INPUT_MERGE;
    bool draining = midi_input_storage_draining(&midi_input, merge && tud_ready());
    return !*panic && !midi_stopped_this_iteration &&
           !(midi_input.source != MIDI_INPUT_TRS && usb_stop_requested) &&
           !draining && !midi_input_pending();
}

static void preset_apply_stop(void *context, note_output_action_t action)
{
    (void)context;
    apply_note_action(action, midi_control.bend, false);
    write_assign_output();
}

static bool poll_midi_one(void *context, midi_input_source_t source)
{
    midi_parser_t *parser = context;
    midi_event_t event;
    if (source == MIDI_INPUT_TRS) {
        if (!uart_is_readable(MIDI_UART_INSTANCE)) return false;
        uint8_t byte = uart_getc(MIDI_UART_INSTANCE);
        bool accept = midi_input_accepts(&midi_input, source);
#ifdef PICO_CV_CDC_DIAGNOSTICS
        ++trs_rx;
        trs_discard += !accept;
#endif
        if (accept && midi_parser_process_byte(parser, byte, &event))
            apply_midi_event(source, &event);
        return true;
    }

    uint8_t packet[4];
    if (!tud_midi_packet_read(packet)) return false;
#ifdef PICO_CV_CDC_DIAGNOSTICS
    ++usb_rx;
#endif
    if (midi_input_accepts(&midi_input, source) && tud_ready() &&
        usb_midi_packet_decode(packet, &event)) {
        /* 停止通知と発音処理の前後関係を、パケット1件の範囲で確定する。 */
        uint32_t irq_state = save_and_disable_interrupts();
        bool accept = !usb_stop_requested;
        if (accept) apply_midi_event(source, &event);
        restore_interrupts(irq_state);
        if (accept) return true;
    }
#ifdef PICO_CV_CDC_DIAGNOSTICS
    ++usb_discard;
#endif
    return true;
}

static void poll_midi_inputs(midi_parser_t *parser)
{
    /* 受信が続いていても各ポート8単位で出力期限の処理へ戻る。 */
    midi_input_poll_pair(&midi_input, 8, poll_midi_one, parser);
    if (!uart_is_readable(MIDI_UART_INSTANCE))
        midi_input_drained(&midi_input, MIDI_INPUT_TRS);
    if (tud_ready() && tud_midi_available() == 0)
        midi_input_drained(&midi_input, MIDI_INPUT_USB);
}

typedef struct {
    midi_parser_t *parser;
    ui_settings_t *settings;
    ui_event_t *input;
} midi_loop_context_t;

static void confirm_input(void *context)
{
    midi_loop_context_t *loop = context;
    if (ui_confirm_midi_input(&ui, loop->input, loop->settings)) {
        store_settings(*loop->settings);
    }
    if (ui_confirm_clock_source(&ui, loop->input, loop->settings) &&
        arp.clock_source != ui.home_arp.clock_source) {
        apply_note_action(arp_set_clock_source(&arp, &note_output,
                          ui.home_arp.clock_source, midi_control.bend), midi_control.bend, false);
        ui.home_arp.hold = false;
        /* 確定前に溜まったStartやClockを、新しいクロック源へ持ち込まない。 */
        midi_input_discard_selected(&midi_input);
        midi_parser_init(loop->parser);
        write_assign_output();
    }
}

static void service_stop(void *context)
{
    midi_loop_context_t *loop = context;
    service_midi_input_stop(loop->parser, loop->settings->midi_input);
}

static void receive_midi(void *context)
{
    midi_loop_context_t *loop = context;
    poll_midi_inputs(loop->parser);
}

/* 補間はIRQ有効のまま計算し、DAC出力と状態の確定だけを保護する。 */
static void update_pitch(bool raise_gate, bool finish_glide, uint64_t now_us)
{
    if (midi_input.source == MIDI_INPUT_TRS) {
        write_pitch_output(finish_glide ? glide_finish(&note_output.glide, midi_control.bend) :
            note_output_update_pitch(&note_output, midi_control.bend, now_us, raise_gate));
        if (raise_gate) gpio_put(GATE_OUTPUT_PIN, 1);
        return;
    }

    if (usb_stop_requested) return;
    glide_t next;
    glide_output_t output;
    if (finish_glide) {
        next = note_output.glide;
        output = glide_finish(&next, midi_control.bend);
    } else {
        output = note_output_prepare_pitch(&note_output, &next, midi_control.bend, now_us, raise_gate);
    }
    uint32_t irq_state = save_and_disable_interrupts();
    bool commit = !usb_stop_requested;
    if (commit) {
        write_pitch_output(output);
        if (raise_gate) gpio_put(GATE_OUTPUT_PIN, 1);
    }
    restore_interrupts(irq_state);
    /* IRQは通知だけを行う。停止処理には実際に出力した状態を渡す。 */
    if (commit) note_output_commit_pitch(&note_output, &next);
}

static void poll_arp_output(uint64_t now_us)
{
    bool was_running = arp.running;
    bool was_accented = arp.accent;
    apply_performance_action(arp_poll(&arp, &note_output, midi_control.bend, now_us), false);
    if (arp.running != was_running || arp.accent != was_accented) write_assign_output();
}

static void poll_gate_deadline(void *context)
{
    midi_loop_context_t *loop = context;
    uint64_t now_us = time_us_64();
    if (arp.enabled) {
        if (loop->input->panic || !arp_due(&arp, &note_output, now_us)) return;
        if (midi_input.source == MIDI_INPUT_TRS) {
            poll_arp_output(now_us);
        } else {
            /* 期限による発音も、USBパケットと同じ停止確認の内側で確定する。 */
            uint32_t irq_state = save_and_disable_interrupts();
            if (!usb_stop_requested) {
                poll_arp_output(now_us);
            }
            restore_interrupts(irq_state);
        }
        return;
    }
    note_output_action_t action = note_output_poll(&note_output, now_us);
    if (action.gate_changed && action.gate_high) update_pitch(true, false, now_us);
}

static void poll_glide(void *context)
{
    midi_loop_context_t *loop = context;
    if (note_output_is_playing(&note_output) && (!arp.enabled || !loop->input->panic)) {
        update_pitch(false, false, time_us_64());
    }
}

static const midi_loop_ops_t midi_loop_ops = {
    .confirm_input = confirm_input,
    .service_stop = service_stop,
    .receive = receive_midi,
    .gate_deadline = poll_gate_deadline,
    .glide_tick = poll_glide,
};
int main(void)
{
    midi_parser_t parser;

    gpio_init(GATE_OUTPUT_PIN);
    gpio_put(GATE_OUTPUT_PIN, 0);
    gpio_set_dir(GATE_OUTPUT_PIN, GPIO_OUT);

    gpio_init(UI_LED_A_PIN);
    gpio_put(UI_LED_A_PIN, 0);
    gpio_set_dir(UI_LED_A_PIN, GPIO_OUT);

    arp_init(&arp);
    midi_control_init(&midi_control);
    midi_parser_init(&parser);
    mcp4922_init();
    mcp4922_write(MCP4922_CHANNEL_A, 0);
    note_playback_init(&note_output, &pitch_cv_config);
    mcp4922_write(MCP4922_CHANNEL_B, 0);
    glide_time_control_init(&glide_time_control);
    saved_settings_t initial = settings_load(&settings_flash);
    store_settings(initial.ui);
    midi_input.source = initial.ui.midi_input;
    experiment_gate_mode = initial.gate_mode;
    midi_control_apply(&midi_control, initial.ui.midi, &note_output, time_us_64());
    midi_control_assign_set_iir(&midi_control, initial.ui.assign_smooth);
    glide_pot_adc_init(time_us_64());
    uint16_t initial_pot;
    while (glide_pot_adc_poll(time_us_64(), &initial_pot) != POT_ADC_GLIDE) tight_loop_contents();
    glide_time_control_sample(&glide_time_control, initial_pot, initial.ui.pot_mapping);
    experiment_glide_pot_raw = initial_pot;
    experiment_glide_pot_filtered_raw = glide_time_control.filtered_raw;
    experiment_glide_pot_time_ms = glide_time_control.time_ms;
    experiment_glide_effective_time_ms = glide_time_control.time_ms;
    ui_init(&ui);
    ui.gate_mode = experiment_gate_mode;
    ui_home_set_arp(&ui, arp.enabled, arp.bpm);
    ui_enable_direct_edit(&ui);
    ui_hardware_init(&ui_input, &ui_oled);
    draw_ui(&initial.ui, experiment_glide_effective_time_ms);
    uart_init(MIDI_UART_INSTANCE, MIDI_UART_BAUD);
    gpio_set_function(MIDI_UART_RX_PIN, GPIO_FUNC_UART);
    uint64_t last_screen_us = 0;
    bool blink_redraw = false;
    uint64_t next_assign_tick_us = time_us_64() + ASSIGN_IIR_PERIOD_US;
    bool panic_screen_pending = false;
    const tusb_rhport_init_t usb = {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };
    tusb_init(0, &usb);

    while (true) {
        midi_stopped_this_iteration = false;
        ui_settings_t settings = read_settings();
        store_settings(settings);
        bool previous_hold = arp.hold;
        uint32_t previous_channel = midi_control.settings.channel;
        midi_control_action_t settings_action = midi_control_apply(
            &midi_control, settings.midi, &note_output, time_us_64());
        bool channel_changed = midi_control.settings.channel != previous_channel;
        if (channel_changed) {
            midi_stopped_this_iteration = true;
            arp_cancel(&arp);
        }
        apply_note_action(settings_action.note, midi_control.bend, false);
        if (channel_changed) interrupt_arp_edit();
        write_pitch_output(settings_action.pitch);
        write_assign_output();
        tud_task_ext(0, false);
        ui_screen_t previous_screen = ui.screen;
        unsigned previous_preset_slot = ui.preset_slot;
        ui_home_item_t previous_selection = ui.home_selection;
        midi_input_source_t previous_input = settings.midi_input;
        ui_event_t input = ui_hardware_input(&ui_input, time_us_64());
        bool arp_toggled = input.arp_pressed && !input.panic;
        if (arp_toggled) {
            apply_note_action(arp_set_enabled(&arp, &note_output, !arp.enabled, midi_control.bend),
                              midi_control.bend, false);
            if (!arp.enabled) interrupt_arp_edit();
            ui_home_set_arp(&ui, arp.enabled, arp.bpm);
            if (arp.enabled) ui_show_arp_overview(&ui);
            /* モード切替と同時のENTERやGATE SWは、どちらのモードにも適用しない。 */
            input.rotation = 0;
            input.enter = false;
            input.back = false;
            input.gate_pressed = false;
            write_assign_output();
        }
        midi_loop_context_t loop = {&parser, &settings, &input};
        midi_loop_run(&midi_loop_ops, &loop);
        if ((previous_screen == UI_EDIT && ui.screen != UI_EDIT) ||
            ((previous_screen == UI_PRESET_SELECT || previous_screen == UI_PRESET_OVERWRITE) &&
             ui.screen == UI_MENU)) {
            /* 停止と同時の入力で、取り消した編集を開き直さない。 */
            input.rotation = 0;
            input.enter = false;
            input.back = false;
        }
        /* MIDIと出力期限を処理した後で、完了済みADCだけを取得する。 */
        uint16_t pot_raw;
        pot_adc_sample_t pot = glide_pot_adc_poll(time_us_64(), &pot_raw);
        if (pot == POT_ADC_GLIDE) {
            glide_time_control_sample(&glide_time_control, pot_raw,
                                      experiment_glide_pot_mapping);
            experiment_glide_pot_raw = pot_raw;
            experiment_glide_pot_filtered_raw = glide_time_control.filtered_raw;
        } else if (pot == POT_ADC_AUX && arp.enabled) {
            arp_sample_tempo(&arp, &tempo_pot_q8, pot_raw);
        }
        /* mapping変更はADCの次サンプルを待たず候補値へ反映する。 */
        glide_time_control_refresh(&glide_time_control, experiment_glide_pot_mapping);
        experiment_glide_pot_time_ms = glide_time_control.time_ms;
        experiment_glide_effective_time_ms = glide_time_control_select(
            &glide_time_control, experiment_glide_time_source, experiment_glide_time_ms);
        uint64_t now_us = time_us_64();
        if (now_us >= next_assign_tick_us) {
            midi_control_assign_tick(&midi_control);
            write_assign_output();
            next_assign_tick_us += ASSIGN_IIR_PERIOD_US;
            if (next_assign_tick_us <= now_us) {
                /* 遅れた周期分を同時刻にまとめて出力しない。 */
                next_assign_tick_us = now_us + ASSIGN_IIR_PERIOD_US;
            }
        }
        if (note_led_off_at_us != 0 && now_us >= note_led_off_at_us) {
            gpio_put(UI_LED_A_PIN, 0);
            note_led_off_at_us = 0;
        }
        ui.gate_mode = experiment_gate_mode == NOTE_OUTPUT_RETRIGGER ?
            NOTE_OUTPUT_RETRIGGER : NOTE_OUTPUT_LEGATO;
        ui_home_set_arp(&ui, arp.enabled, arp.bpm);
        bool status_changed = ui_home_set_status(&ui,
            input.panic || panic_screen_pending || now_us < panic_until_us,
            experiment_glide_time_source != GLIDE_TIME_SOURCE_POT);
        bool was_scrolling = ui_scroll_active(&ui);
        ui.stopped = arp_storage_stopped(&arp, &note_output);
        arp_pattern_t previous_pattern = ui.home_arp.pattern;
        arp_rate_t previous_rate = ui.home_arp.rate;
        uint8_t previous_octaves = ui.home_arp.octaves;
        uint8_t previous_gate_length = ui.home_arp.gate_length;
        accent_mode_t previous_accent_mode = ui.home_arp.accent_mode;
        uint8_t previous_accent_level = ui.home_arp.accent_level;
        rhythm_id_t previous_rhythm = ui.home_arp.rhythm;
        arp_mode_t previous_mode = ui.home_arp.mode;
        arp_chord_t previous_chord = ui.home_arp.chord;
        arp_diatonic_t previous_diatonic = ui.home_arp.diatonic;
        uint32_t previous_glide_mode = settings.glide_mode;
        uint32_t previous_gate_mode = ui.gate_mode;
        uint32_t previous_pot_mapping = settings.pot_mapping;
        if (ui_step(&ui, input, &settings)) {
            store_settings(settings);
            service_midi_input_stop(&parser, settings.midi_input);
            if (settings.pot_mapping != previous_pot_mapping) {
                glide_time_control_refresh(&glide_time_control, settings.pot_mapping);
                experiment_glide_pot_time_ms = glide_time_control.time_ms;
                experiment_glide_effective_time_ms = glide_time_control_select(
                    &glide_time_control, experiment_glide_time_source, experiment_glide_time_ms);
            }
        }
        if (previous_screen == UI_MENU && ui.screen == UI_PRESET_SELECT) {
            preset_result_t catalog = preset_catalog(&preset_flash, &ui.preset_used);
            ui.preset_catalog_error = catalog != PRESET_OK && catalog != PRESET_EMPTY;
        }
        bool basic_glide_changed = !arp.enabled && input.glide_pressed &&
            settings.glide_mode != previous_glide_mode;
        if (basic_glide_changed && settings.glide_mode == GLIDE_OFF && !input.panic) {
            update_pitch(false, true, time_us_64());
        }
        experiment_gate_mode = ui.gate_mode;
        bool preset_loaded = false;
        if (ui.storage_request == UI_STORAGE_PRESET_SAVE || ui.storage_request == UI_STORAGE_PRESET_LOAD) {
            /* LOADの停止確認とRAM適用をUSB停止通知に対して一つの処理にする。 */
            bool loading = ui.storage_request == UI_STORAGE_PRESET_LOAD;
            uint32_t irq_state = loading ? save_and_disable_interrupts() : 0;
            preset_loaded = preset_handle_request(&preset_flash, &ui, &settings, &arp,
                &note_output, midi_control.bend, preset_access_allowed, &input.panic, preset_apply_stop);
            if (loading) restore_interrupts(irq_state);
            ui.screen = UI_PRESET_RESULT;
            if (preset_loaded) {
                store_settings(settings);
                /* チャンネルとBend幅は同一。Assign設定を出力前に切り替える。 */
                (void)midi_control_apply(&midi_control, settings.midi, &note_output, now_us);
                experiment_gate_mode = ui.gate_mode;
                experiment_glide_time_source = GLIDE_TIME_SOURCE_POT;
                experiment_glide_effective_time_ms = glide_time_control.time_ms;
                status_changed |= ui_home_set_status(&ui, panic_screen_pending || now_us < panic_until_us, false);
            }
        }
        if (ui.storage_request != UI_STORAGE_NONE) {
            saved_settings_t current = {settings, experiment_gate_mode == NOTE_OUTPUT_RETRIGGER ?
                NOTE_OUTPUT_RETRIGGER : NOTE_OUTPUT_LEGATO};
            /* 未処理のMIDIがあれば、Note Onの可能性があるため書き込まない。 */
            bool can_write = arp_storage_stopped(&arp, &note_output) && !midi_input_pending() &&
                (midi_input.source != MIDI_INPUT_MERGE || preset_access_allowed(&input.panic));
            if (settings_handle_request(&settings_flash, &ui, can_write, &current)) {
                settings = current.ui;
                store_settings(settings);
                service_midi_input_stop(&parser, settings.midi_input);
                experiment_gate_mode = current.gate_mode;
                ui.gate_mode = current.gate_mode;
                experiment_glide_time_source = GLIDE_TIME_SOURCE_POT;
                glide_time_control_refresh(&glide_time_control, settings.pot_mapping);
                experiment_glide_pot_time_ms = glide_time_control.time_ms;
                experiment_glide_effective_time_ms = glide_time_control.time_ms;
            }
        }
        uint32_t smooth = ui_assign_smooth(&ui, &settings);
        bool smooth_changed = smooth != midi_control.assign_iir_mode;
        if (smooth_changed) midi_control_assign_set_iir(&midi_control, smooth);
        if (input.panic) {
            arp_cancel(&arp);
            apply_note_action(midi_control_panic(&midi_control, &note_output),
                              midi_control.bend, false);
            panic_until_us = now_us + 1500000u;
            /* 次のNote Onでタイマーが解除されても、最初の停止画面は描画する。 */
            panic_screen_pending = true;
        }
        bool arp_edit_changed = preset_loaded || ui.home_arp.pattern != previous_pattern ||
                                ui.home_arp.rate != previous_rate || ui.home_arp.octaves != previous_octaves ||
                                ui.home_arp.gate_length != previous_gate_length ||
                                ui.home_arp.rhythm != previous_rhythm ||
                                ui.home_arp.mode != previous_mode ||
                                ui.home_arp.chord != previous_chord ||
                                ui.home_arp.diatonic.key != previous_diatonic.key ||
                                ui.home_arp.diatonic.scale != previous_diatonic.scale ||
                                ui.home_arp.diatonic.voicing != previous_diatonic.voicing ||
                                ui.home_arp.diatonic.outside != previous_diatonic.outside;
        bool accent_changed = ui.home_arp.accent_mode != previous_accent_mode ||
                              ui.home_arp.accent_level != previous_accent_level;
        if (arp_edit_changed) apply_ui_arp_settings();
        if (arp.hold != ui.home_arp.hold) {
            apply_note_action(arp_set_hold(&arp, &note_output, ui.home_arp.hold, midi_control.bend),
                              midi_control.bend, false);
        }
        unsigned external_bpm = 0;
        (void)arp_external_bpm(&arp, &external_bpm);
        ui.home_arp.external_bpm = external_bpm;
        ui.home_arp.clock_status = arp_external_status(&arp);
        ui.home_arp.clock_master_valid = arp.external.master_valid;
        ui.home_arp.clock_master = arp.external.master;
        bool hold_changed = arp.hold != previous_hold;
        if (input.panic || smooth_changed || arp_edit_changed || accent_changed || hold_changed)
            write_assign_output();
        arp_edit_changed |= accent_changed || hold_changed;
        if (ui.screen != UI_HOME) panic_screen_pending = false;
        bool home_changed = arp_toggled || status_changed || settings.midi_input != previous_input ||
                            arp_edit_changed || basic_glide_changed ||
                            ui.gate_mode != previous_gate_mode || (arp.enabled && input.glide_pressed);
        bool scrolling = ui_scroll_active(&ui);
        bool selection_changed = previous_selection != ui.home_selection && !scrolling;
        bool urgent = input.panic || ui.screen != previous_screen ||
                      (ui.screen == UI_PRESET_SELECT && ui.preset_slot != previous_preset_slot) ||
                      (arp_edit_changed && ui.screen == UI_EDIT) ||
                      ((home_changed || selection_changed) && ui_home_visible(&ui));
        bool scroll_start = scrolling && !was_scrolling;
        blink_redraw |= ui_edit_blink_update(&edit_blink, &ui, now_us);
        uint32_t frame_interval = scrolling ? UI_SCROLL_FRAME_US : UI_IDLE_FRAME_US;
        /* 通常のアニメーションは1 pxごとに転送し、画面遷移は旧フレームを打ち切る。 */
        if (!ui_oled.failed && (urgent || scroll_start ||
            ((blink_redraw || now_us - last_screen_us >= frame_interval) && !ui_oled_busy(&ui_oled)))) {
            if (!urgent && scrolling) ui_scroll_advance(&ui);
            draw_ui(&settings, experiment_glide_effective_time_ms);
            blink_redraw = false;
            panic_screen_pending = false;
            last_screen_us = now_us;
        }
        /* 進行中のI2Cは完了だけ確認し、次の転送はMIDIの残りを処理してから始める。 */
        if (ui_oled.write_pending || !midi_input_pending()) {
            ui_hardware_display(&ui_oled, now_us);
        }
#ifdef PICO_CV_CDC_DIAGNOSTICS
        if (!midi_input_pending()) poll_cdc_diagnostics(now_us);
#endif
        tight_loop_contents();
    }
}
