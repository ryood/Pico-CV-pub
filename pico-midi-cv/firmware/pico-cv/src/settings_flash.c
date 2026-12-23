/* 設定スロットに対するPico SDKのFlash操作。 */
#include "settings_flash.h"

#include <string.h>

#include "hardware/flash.h"
#include "hardware/sync.h"

#define SETTINGS_FLASH_OFFSET (PICO_FLASH_SIZE_BYTES - SETTINGS_SLOT_COUNT * FLASH_SECTOR_SIZE)

_Static_assert(SETTINGS_PAGE_SIZE == FLASH_PAGE_SIZE, "Flash page size mismatch");
_Static_assert(SETTINGS_FLASH_OFFSET % FLASH_SECTOR_SIZE == 0, "Flash sector alignment");
_Static_assert(2u * FLASH_PAGE_SIZE <= FLASH_SECTOR_SIZE, "Settings slot too small");

extern const uint8_t __flash_binary_end;

static bool storage_available(void)
{
    return (uintptr_t)&__flash_binary_end <= XIP_BASE + SETTINGS_FLASH_OFFSET;
}

static uint32_t slot_offset(unsigned slot)
{
    return SETTINGS_FLASH_OFFSET + slot * FLASH_SECTOR_SIZE;
}

static void read_page(void *context, unsigned slot, unsigned page, uint32_t *data)
{
    (void)context;
    if (!storage_available()) {
        memset(data, 0xff, FLASH_PAGE_SIZE);
        return;
    }
    memcpy(data, (const void *)(XIP_BASE + slot_offset(slot) + page * FLASH_PAGE_SIZE),
           FLASH_PAGE_SIZE);
}

static bool erase_slot(void *context, unsigned slot)
{
    (void)context;
    if (!storage_available()) return false;
    uint32_t offset = slot_offset(slot);
    /* 単一コアで動作する。XIP停止中にFlash上の割り込み処理を呼ばない。 */
    uint32_t interrupts = save_and_disable_interrupts();
    flash_range_erase(offset, FLASH_SECTOR_SIZE);
    restore_interrupts(interrupts);
    const uint32_t *words = (const uint32_t *)(XIP_BASE + offset);
    for (unsigned i = 0; i < FLASH_SECTOR_SIZE / sizeof(*words); ++i) {
        if (words[i] != UINT32_MAX) return false;
    }
    return true;
}

static void program_page(void *context, unsigned slot, unsigned page, const uint32_t *data)
{
    (void)context;
    uint32_t interrupts = save_and_disable_interrupts();
    flash_range_program(slot_offset(slot) + page * FLASH_PAGE_SIZE,
                        (const uint8_t *)data, FLASH_PAGE_SIZE);
    restore_interrupts(interrupts);
}

const settings_store_t settings_flash = {
    .read = read_page,
    .erase = erase_slot,
    .program = program_page,
};
