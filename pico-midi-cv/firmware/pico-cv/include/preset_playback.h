/* PRESET要求を確定済みの演奏設定と停止処理に接続する。 */
#ifndef PRESET_PLAYBACK_H
#define PRESET_PLAYBACK_H

#include "ui.h"

typedef void (*preset_stop_output_t)(void *context, note_output_action_t action);

/* PRESET要求を一度だけ消費する。stopはFlash操作・設定反映前に停止出力を確定する。
 * allowedは未処理MIDI・停止通知など、押鍵以外の外部条件を検査する。
 * LOAD成功時だけtrue。呼出側は更新されたUI設定を演奏系へ反映する。 */
bool preset_handle_request(const preset_store_t *store, ui_t *ui, ui_settings_t *settings,
                           arp_t *arp, note_output_t *output, uint16_t bend,
                           preset_write_allowed_t allowed, void *context,
                           preset_stop_output_t stop);

#endif
