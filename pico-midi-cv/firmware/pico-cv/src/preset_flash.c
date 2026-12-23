/* PRESET専用セクタへのPico SDKのFlash操作。 */
#include "preset_flash.h"
#include "settings_store.h"

#include <string.h>

#include "hardware/flash.h"
#include "hardware/sync.h"

#define SETTINGS_OFFSET (PICO_FLASH_SIZE_BYTES - SETTINGS_SLOT_COUNT * FLASH_SECTOR_SIZE)

_Static_assert(PRESET_PAGE_SIZE == FLASH_PAGE_SIZE, "Preset page alignment");
_Static_assert(PRESET_SECTOR_SIZE == FLASH_SECTOR_SIZE, "Preset sector alignment");
_Static_assert(PRESET_FLASH_OFFSET % FLASH_SECTOR_SIZE == 0, "Preset offset alignment");
_Static_assert(PRESET_FLASH_OFFSET + PRESET_BANK_COUNT * FLASH_SECTOR_SIZE == SETTINGS_OFFSET,
               "Preset region must end at the existing SETTINGS region");

static uint32_t bank_offset(unsigned bank)
{
    return PRESET_FLASH_OFFSET + bank * FLASH_SECTOR_SIZE;
}

static void read_page(void *context, unsigned bank, unsigned page, uint8_t *data)
{
    (void)context;
    uint32_t offset = bank_offset(bank) + page * FLASH_PAGE_SIZE;
    memcpy(data, (const void *)(XIP_BASE + offset), FLASH_PAGE_SIZE);
}

static bool erase_bank(void *context, unsigned bank)
{
    (void)context;
    if (bank >= PRESET_BANK_COUNT) return false;
    uint32_t offset = bank_offset(bank);
    /* 現行の単一コア構成ではXIPが止まる間だけ割り込みを禁止する。 */
    uint32_t interrupts = save_and_disable_interrupts();
    flash_range_erase(offset, FLASH_SECTOR_SIZE);
    restore_interrupts(interrupts);
    const uint32_t *words = (const uint32_t *)(XIP_BASE + offset);
    for (unsigned i = 0; i < FLASH_SECTOR_SIZE / sizeof(*words); ++i) {
        if (words[i] != UINT32_MAX) return false;
    }
    return true;
}

static bool program_page(void *context, unsigned bank, unsigned page, const uint8_t *data)
{
    (void)context;
    if (bank >= PRESET_BANK_COUNT || page >= FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE) return false;
    uint32_t interrupts = save_and_disable_interrupts();
    flash_range_program(bank_offset(bank) + page * FLASH_PAGE_SIZE, data, FLASH_PAGE_SIZE);
    restore_interrupts(interrupts);
    return true;
}

const preset_store_t preset_flash = {
    .read = read_page,
    .erase = erase_bank,
    .program = program_page,
};
