/* PRESETの保存値と、演奏処理から独立した保存API。 */
#ifndef PRESET_STORE_H
#define PRESET_STORE_H

#include <stdbool.h>
#include <stdint.h>

#define PRESET_SLOT_COUNT 8u
#define PRESET_NAME_MAX 8u
#define PRESET_PAGE_SIZE 256u
#define PRESET_SECTOR_SIZE 4096u
#define PRESET_FLASH_OFFSET 0x3FC000u
#define PRESET_BANK_COUNT 2u

typedef struct {
    uint8_t assign_source, assign_cc, assign_smooth;
    uint8_t glide_mode, glide_rate_mode, glide_curve, arp_glide_on;
    uint8_t gate_mode;
    uint32_t retrigger_us;
    uint8_t arp_mode, chord_type, key, scale, voicing, out_of_scale;
    uint8_t order, step, octaves, gate_length, accent_mode, accent_level;
    char rhythm_name[PRESET_NAME_MAX + 1u];
} preset_t;

typedef struct {
    void *context;
    void (*read)(void *context, unsigned bank, unsigned page, uint8_t *data);
    bool (*erase)(void *context, unsigned bank);
    bool (*program)(void *context, unsigned bank, unsigned page, const uint8_t *data);
} preset_store_t;

typedef enum {
    PRESET_OK, PRESET_EMPTY, PRESET_BUSY, PRESET_INVALID,
    PRESET_RHYTHM_MISSING, PRESET_UNSUPPORTED, PRESET_CORRUPT, PRESET_IO_ERROR
} preset_result_t;

typedef bool (*preset_write_allowed_t)(void *context);

/* スロット番号は1～8。呼出側は停止状態と未処理MIDIを確認する。 */
preset_result_t preset_save(const preset_store_t *store, unsigned slot, bool stopped,
                            const preset_t *preset);

/* 非現用セクタを消去する直前にも停止条件を確認する。 */
preset_result_t preset_save_guarded(const preset_store_t *store, unsigned slot, bool stopped,
                                    const preset_t *preset, preset_write_allowed_t allowed,
                                    void *context);

/* 確定済みスナップショットの使用スロットを返す。空ならビットマップは0。 */
preset_result_t preset_catalog(const preset_store_t *store, uint8_t *used);

/* Flashを変更しない。成功時だけ設定値と解決済みのRhythm IDを返す。 */
preset_result_t preset_load(const preset_store_t *store, unsigned slot, bool stopped,
                            preset_t *preset, unsigned *rhythm_id);

#endif
