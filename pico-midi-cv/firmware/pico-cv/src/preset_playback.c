/* 確定済み設定の取得と、検証済みPRESETの停止中適用。 */
#include "preset_playback.h"

#include <string.h>

#include "note_playback.h"
#include "note_manager.h"

static preset_t capture(const ui_t *ui, const ui_settings_t *settings)
{
    preset_t value = {
        .assign_source = (uint8_t)settings->midi.assign_source,
        .assign_cc = (uint8_t)settings->midi.assign_cc,
        .assign_smooth = (uint8_t)settings->assign_smooth,
        .glide_mode = (uint8_t)settings->glide_mode,
        .glide_rate_mode = (uint8_t)settings->rate_mode,
        .glide_curve = (uint8_t)settings->curve,
        .arp_glide_on = ui_arp_glide_mode(ui, settings->glide_mode) == GLIDE_ALWAYS,
        .gate_mode = (uint8_t)ui->gate_mode,
        .retrigger_us = settings->retrigger_us,
        .arp_mode = (uint8_t)ui->home_arp.mode,
        .chord_type = (uint8_t)ui->home_arp.chord,
        .key = ui->home_arp.diatonic.key,
        .scale = (uint8_t)ui->home_arp.diatonic.scale,
        .voicing = (uint8_t)ui->home_arp.diatonic.voicing,
        .out_of_scale = (uint8_t)ui->home_arp.diatonic.outside,
        .order = (uint8_t)ui->home_arp.pattern,
        .step = (uint8_t)ui->home_arp.rate,
        .octaves = ui->home_arp.octaves,
        .gate_length = ui->home_arp.gate_length,
        .accent_mode = (uint8_t)ui->home_arp.accent_mode,
        .accent_level = ui->home_arp.accent_level
    };
    const char *name = rhythm_preset(ui->home_arp.rhythm)->name;
    memcpy(value.rhythm_name, name, strlen(name) + 1u);
    return value;
}

static void restore(ui_t *ui, ui_settings_t *settings, const preset_t *p, unsigned rhythm)
{
    settings->midi.assign_source = p->assign_source;
    settings->midi.assign_cc = p->assign_cc;
    settings->assign_smooth = p->assign_smooth;
    settings->glide_mode = p->glide_mode;
    settings->rate_mode = p->glide_rate_mode;
    settings->curve = p->glide_curve;
    settings->retrigger_us = p->retrigger_us;
    ui->arp_glide = p->arp_glide_on ? UI_ARP_GLIDE_ON : UI_ARP_GLIDE_OFF;
    ui->gate_mode = p->gate_mode;
    ui->home_arp.mode = (arp_mode_t)p->arp_mode;
    ui->home_arp.chord = (arp_chord_t)p->chord_type;
    ui->home_arp.diatonic = (arp_diatonic_t){
        p->key, (arp_scale_t)p->scale, (arp_voicing_t)p->voicing, (arp_oos_t)p->out_of_scale
    };
    ui->home_arp.pattern = (arp_pattern_t)p->order;
    ui->home_arp.rate = (arp_rate_t)p->step;
    ui->home_arp.octaves = p->octaves;
    ui->home_arp.rhythm = (rhythm_id_t)rhythm;
    ui->home_arp.gate_length = p->gate_length;
    ui->home_arp.accent_mode = (accent_mode_t)p->accent_mode;
    ui->home_arp.accent_level = p->accent_level;
    ui->home_arp.hold = false;
}

typedef struct {
    ui_t *ui;
    arp_t *arp;
    note_output_t *output;
    uint16_t bend;
    preset_write_allowed_t allowed;
    void *context;
    preset_stop_output_t stop;
} preset_access_t;

static bool can_access(const preset_access_t *access)
{
    /* HOLDの保持音だけで演奏中なら最終確定で停止できる。物理押鍵は対象外。 */
    return access->ui->screen != UI_EDIT &&
           (arp_storage_stopped(access->arp, access->output) ||
            (access->arp->enabled && access->arp->hold && access->arp->held_count &&
             !note_manager_has_active_notes())) &&
           access->allowed(access->context);
}

static void stop_playback(preset_access_t *access)
{
    arp_cancel(access->arp);
    note_output_action_t action = note_playback_clear(access->output, access->bend);
    access->ui->home_arp.hold = false;
    access->ui->home_arp.clock_status = arp_external_status(access->arp);
    access->ui->home_arp.external_bpm = 0;
    access->stop(access->context, action);
}

static bool prepare_save(void *context)
{
    preset_access_t *access = context;
    if (!can_access(access)) return false;
    if (access->arp->hold) stop_playback(access);
    return arp_storage_stopped(access->arp, access->output) && access->allowed(access->context);
}

bool preset_handle_request(const preset_store_t *store, ui_t *ui, ui_settings_t *settings,
                           arp_t *arp, note_output_t *output, uint16_t bend,
                           preset_write_allowed_t allowed, void *context,
                           preset_stop_output_t stop)
{
    ui_storage_request_t request = ui->storage_request;
    if (request != UI_STORAGE_PRESET_SAVE && request != UI_STORAGE_PRESET_LOAD) return false;
    ui->storage_request = UI_STORAGE_NONE;
    preset_access_t access = {ui, arp, output, bend, allowed, context, stop};

    if (request == UI_STORAGE_PRESET_SAVE) {
        bool allowed_now = can_access(&access);
        preset_t value = capture(ui, settings);
        /* 保存先と内容の検証後、消去の直前にだけHOLDを解除する。 */
        ui->preset_result = preset_save_guarded(store, ui->preset_slot, allowed_now, &value,
                                                prepare_save, &access);
        return false;
    }

    preset_t value;
    unsigned rhythm;
    ui->preset_result = preset_load(store, ui->preset_slot, true, &value, &rhythm);
    if (ui->preset_result != PRESET_OK) return false;
    if (!can_access(&access)) {
        ui->preset_result = PRESET_BUSY;
        return false;
    }

    stop_playback(&access);
    restore(ui, settings, &value, rhythm);
    return true;
}
