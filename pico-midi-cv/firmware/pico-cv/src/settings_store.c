/* 確定済み設定の検証、二重化、保存完了の判定。 */
#include "settings_store.h"

#include <string.h>

#define SETTINGS_FORMAT 0x50435601u
#define SETTINGS_MIDI_INPUT_TAG 0x4d494e01u
#define SETTINGS_GLIDE_TAG 0x474c4401u
#define SETTINGS_COMMITTED 0x5a174c3bu
#define PAGE_WORDS (SETTINGS_PAGE_SIZE / sizeof(uint32_t))

enum {
    WORD_FORMAT, WORD_SEQUENCE, WORD_BEND, WORD_CHANNEL, WORD_SOURCE,
    WORD_CC, WORD_GLIDE, WORD_RATE, WORD_CURVE, WORD_LOW, WORD_MAPPING,
    WORD_SMOOTH, WORD_GATE, WORD_CRC,
    WORD_MIDI_INPUT_TAG, WORD_MIDI_INPUT, WORD_MIDI_INPUT_CRC,
    WORD_GLIDE_TAG, WORD_GLIDE_MAPPING, WORD_GLIDE_BAR, WORD_GLIDE_CRC
};

_Static_assert(WORD_CRC == 13, "Legacy settings CRC offset must stay fixed");
_Static_assert(WORD_MIDI_INPUT_CRC == 16, "MIDI input extension offsets must stay fixed");
_Static_assert(WORD_GLIDE_TAG == 17 && WORD_GLIDE_CRC < PAGE_WORDS, "Invalid Glide extension layout");

saved_settings_t settings_defaults(void)
{
    return (saved_settings_t){
        .ui = {
            .midi = {2u, 1u, ASSIGN_CC1, 1u},
            .glide_mode = GLIDE_LEGATO_ONLY,
            .rate_mode = GLIDE_TIME_CONSTANT,
            .curve = UI_DEFAULT_GLIDE_CURVE,
            .retrigger_us = 5000u,
            .pot_mapping = UI_DEFAULT_POT_MAPPING,
            .glide_bar = UI_GLIDE_BAR_VALUE,
            .assign_smooth = ASSIGN_IIR_OFF,
            .midi_input = MIDI_INPUT_MERGE,
        },
        .gate_mode = NOTE_OUTPUT_LEGATO,
    };
}

static void encode(uint32_t *words, uint32_t sequence, saved_settings_t settings)
{
    const ui_settings_t *ui = &settings.ui;
    words[WORD_FORMAT] = SETTINGS_FORMAT;
    words[WORD_SEQUENCE] = sequence;
    words[WORD_BEND] = ui->midi.bend_range;
    words[WORD_CHANNEL] = ui->midi.channel;
    words[WORD_SOURCE] = ui->midi.assign_source;
    words[WORD_CC] = ui->midi.assign_cc;
    words[WORD_GLIDE] = ui->glide_mode;
    words[WORD_RATE] = ui->rate_mode;
    words[WORD_CURVE] = ui->curve;
    words[WORD_LOW] = ui->retrigger_us;
    /* 旧Firmwareが基本設定を復元できるよう、CUBICは旧領域でSQUAREにする。 */
    words[WORD_MAPPING] = ui->pot_mapping == GLIDE_POT_MAPPING_CUBIC ?
        GLIDE_POT_MAPPING_QUADRATIC : ui->pot_mapping;
    words[WORD_SMOOTH] = ui->assign_smooth;
    words[WORD_GATE] = settings.gate_mode;
}

static uint32_t checksum(const uint32_t *words, unsigned count)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        crc ^= words[i];
        for (unsigned bit = 0; bit < 32; ++bit) {
            crc = (crc >> 1) ^ (0xedb88320u * (crc & 1u));
        }
    }
    return ~crc;
}

static uint32_t midi_input_checksum(const uint32_t *page)
{
    uint32_t words[WORD_CRC + 2u];
    /* 旧CRCそのものを含めるとCRCの剰余が固定されるため除外する。 */
    memcpy(words, page, WORD_CRC * sizeof(*words));
    words[WORD_CRC] = page[WORD_MIDI_INPUT_TAG];
    words[WORD_CRC + 1u] = page[WORD_MIDI_INPUT];
    return checksum(words, WORD_CRC + 2u);
}

static uint32_t glide_checksum(const uint32_t *page)
{
    uint32_t words[WORD_CRC + 3u];
    /* 連番を含む基本データに拡張を結び付ける。旧CRCとMIDI INPUT拡張は独立。 */
    memcpy(words, page, WORD_CRC * sizeof(*words));
    memcpy(words + WORD_CRC, page + WORD_GLIDE_TAG, 3u * sizeof(*words));
    return checksum(words, WORD_CRC + 3u);
}

static bool read_slot(const settings_store_t *store, unsigned slot,
                      saved_settings_t *settings, uint32_t *sequence)
{
    uint32_t page[PAGE_WORDS];
    store->read(store->context, slot, 1, page);
    if (page[0] != SETTINGS_COMMITTED) return false;
    store->read(store->context, slot, 0, page);
    if (page[WORD_FORMAT] != SETTINGS_FORMAT || page[WORD_CRC] != checksum(page, WORD_CRC) ||
        page[WORD_GATE] > NOTE_OUTPUT_RETRIGGER ||
        page[WORD_MAPPING] > GLIDE_POT_MAPPING_QUADRATIC) return false;

    *settings = (saved_settings_t){
        .ui = {
            .midi = {page[WORD_BEND], page[WORD_CHANNEL], page[WORD_SOURCE], page[WORD_CC]},
            .glide_mode = page[WORD_GLIDE],
            .rate_mode = page[WORD_RATE],
            .curve = page[WORD_CURVE],
            .retrigger_us = page[WORD_LOW],
            .pot_mapping = page[WORD_MAPPING],
            .glide_bar = UI_GLIDE_BAR_VALUE,
            .assign_smooth = page[WORD_SMOOTH],
            /* 拡張が欠落・不正でも、このレコードの既存設定を採用する。 */
            .midi_input = page[WORD_MIDI_INPUT_TAG] == SETTINGS_MIDI_INPUT_TAG &&
                          page[WORD_MIDI_INPUT] <= MIDI_INPUT_MERGE &&
                          page[WORD_MIDI_INPUT_CRC] == midi_input_checksum(page) ?
                          (midi_input_source_t)page[WORD_MIDI_INPUT] : MIDI_INPUT_TRS,
        },
        .gate_mode = page[WORD_GATE],
    };
    *sequence = page[WORD_SEQUENCE];
    settings->ui = ui_settings_validate(settings->ui);
    uint32_t validated[WORD_CRC];
    encode(validated, *sequence, *settings);
    if (memcmp(validated, page, sizeof(validated)) != 0) return false;

    if (page[WORD_GLIDE_TAG] == SETTINGS_GLIDE_TAG &&
        page[WORD_GLIDE_MAPPING] <= GLIDE_POT_MAPPING_CUBIC &&
        page[WORD_GLIDE_BAR] <= UI_GLIDE_BAR_POSITION &&
        page[WORD_GLIDE_CRC] == glide_checksum(page)) {
        settings->ui.pot_mapping = page[WORD_GLIDE_MAPPING];
        settings->ui.glide_bar = page[WORD_GLIDE_BAR];
    }
    return true;
}

static int latest_slot(const settings_store_t *store, saved_settings_t *settings,
                       uint32_t *sequence)
{
    int latest = -1;
    for (unsigned slot = 0; slot < SETTINGS_SLOT_COUNT; ++slot) {
        saved_settings_t candidate;
        uint32_t serial;
        if (!read_slot(store, slot, &candidate, &serial)) continue;
        /* 連番がUINT32_MAXから0に戻っても直近のスロットを選ぶ。 */
        if (latest < 0 || (serial != *sequence && serial - *sequence < 0x80000000u)) {
            latest = (int)slot;
            *settings = candidate;
            *sequence = serial;
        }
    }
    return latest;
}

saved_settings_t settings_load(const settings_store_t *store)
{
    saved_settings_t settings = settings_defaults();
    uint32_t sequence = 0;
    latest_slot(store, &settings, &sequence);
    return settings;
}

static bool save(const settings_store_t *store, saved_settings_t settings)
{
    saved_settings_t previous;
    uint32_t sequence = 0;
    unsigned slot = latest_slot(store, &previous, &sequence) == 0 ? 1u : 0u;
    if (!store->erase(store->context, slot)) return false;

    uint32_t page[PAGE_WORDS];
    uint32_t readback[PAGE_WORDS];
    memset(page, 0xff, sizeof(page));
    encode(page, sequence + 1u, settings);
    page[WORD_CRC] = checksum(page, WORD_CRC);
    /* 旧CRCを維持し、拡張CRCは連番を含む同じレコード全体に結び付ける。 */
    page[WORD_MIDI_INPUT_TAG] = SETTINGS_MIDI_INPUT_TAG;
    page[WORD_MIDI_INPUT] = settings.ui.midi_input;
    page[WORD_MIDI_INPUT_CRC] = midi_input_checksum(page);
    page[WORD_GLIDE_TAG] = SETTINGS_GLIDE_TAG;
    page[WORD_GLIDE_MAPPING] = settings.ui.pot_mapping;
    page[WORD_GLIDE_BAR] = settings.ui.glide_bar;
    page[WORD_GLIDE_CRC] = glide_checksum(page);
    store->program(store->context, slot, 0, page);
    store->read(store->context, slot, 0, readback);
    if (memcmp(page, readback, sizeof(page)) != 0) return false;

    /* データを照合してから別ページに完了印を置く。先の有効スロットは消さない。 */
    memset(page, 0xff, sizeof(page));
    page[0] = SETTINGS_COMMITTED;
    store->program(store->context, slot, 1, page);
    store->read(store->context, slot, 1, readback);
    return readback[0] == SETTINGS_COMMITTED;
}

bool settings_handle_request(const settings_store_t *store, ui_t *ui,
                             bool stopped, saved_settings_t *settings)
{
    ui_storage_request_t request = ui->storage_request;
    if (request != UI_STORAGE_SAVE && request != UI_STORAGE_RESET) return false;
    ui->storage_request = UI_STORAGE_NONE;
    ui->screen = UI_STORAGE_RESULT;
    bool reset = request == UI_STORAGE_RESET;
    saved_settings_t candidate = reset ? settings_defaults() : *settings;
    if (!stopped) {
        ui->storage_result = UI_STORAGE_STOP;
    } else if (!save(store, candidate)) {
        ui->storage_result = UI_STORAGE_FAILED;
    } else if (reset) {
        *settings = candidate;
        ui->storage_result = UI_STORAGE_RESET_DONE;
        return true;
    } else {
        ui->storage_result = UI_STORAGE_SAVED;
    }
    return false;
}
