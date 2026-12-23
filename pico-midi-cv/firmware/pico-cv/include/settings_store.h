/* 二つのFlashスロットによる設定保存とUIからの実行。 */
#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

#include "ui.h"

#define SETTINGS_PAGE_SIZE 256u
#define SETTINGS_SLOT_COUNT 2u

typedef struct {
    ui_settings_t ui;
    uint32_t gate_mode;
} saved_settings_t;

typedef struct {
    void *context;
    void (*read)(void *context, unsigned slot, unsigned page, uint32_t *data);
    bool (*erase)(void *context, unsigned slot);
    void (*program)(void *context, unsigned slot, unsigned page, const uint32_t *data);
} settings_store_t;

saved_settings_t settings_defaults(void);
/* 有効なレコードがなければファーム既定値を返す。 */
saved_settings_t settings_load(const settings_store_t *store);
/* 要求を消費する。RESETは保存成功時だけsettingsへ適用してtrueを返す。 */
bool settings_handle_request(const settings_store_t *store, ui_t *ui,
                             bool stopped, saved_settings_t *settings);

#endif
