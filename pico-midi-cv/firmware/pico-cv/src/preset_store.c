/* PRESET v1の固定長形式、検証と二重化保存。 */
#include "preset_store.h"

#include <string.h>

#include "arp.h"
#include "glide.h"
#include "midi_control.h"

#define PRESET_MAGIC 0x54535250u
#define PRESET_VERSION 1u
#define PRESET_COMMIT 0x54494D43u

enum {
    HEADER_MAGIC = 0, HEADER_VERSION = 4, HEADER_LENGTH = 8,
    HEADER_GENERATION = 12, HEADER_USED = 16, HEADER_CRC = 20,
    HEADER_SIZE = 32, RECORD_SIZE = 64, RECORD_RETRIGGER = 20, RECORD_RHYTHM = 24,
    DATA_LENGTH = HEADER_SIZE + PRESET_SLOT_COUNT * RECORD_SIZE,
    DATA_PAGES = (DATA_LENGTH + PRESET_PAGE_SIZE - 1u) / PRESET_PAGE_SIZE
};

_Static_assert(RECORD_RHYTHM + PRESET_NAME_MAX <= RECORD_SIZE, "Preset record overflow");
_Static_assert((DATA_PAGES + 1u) * PRESET_PAGE_SIZE <= PRESET_SECTOR_SIZE, "Preset sector overflow");

typedef struct {
    uint8_t bytes[DATA_PAGES * PRESET_PAGE_SIZE];
} snapshot_t;

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_u32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8u * i));
}

static uint32_t snapshot_crc(const snapshot_t *snapshot)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < DATA_LENGTH; ++i) {
        uint8_t byte = i >= HEADER_CRC && i < HEADER_CRC + 4u ? 0 : snapshot->bytes[i];
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static bool name_valid(const char *name)
{
    unsigned length = 0;
    while (length <= PRESET_NAME_MAX && name[length] != '\0') {
        char c = name[length++];
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != ' ') return false;
    }
    return length != 0 && length <= PRESET_NAME_MAX && name[0] != ' ' && name[length - 1u] != ' ';
}

static bool preset_valid(const preset_t *p)
{
    return p->assign_source <= ASSIGN_OFF && p->assign_cc <= 119u &&
           p->assign_smooth <= ASSIGN_IIR_100_MS && p->glide_mode <= GLIDE_LEGATO_ONLY &&
           p->glide_rate_mode <= GLIDE_RATE_CONSTANT && p->glide_curve <= GLIDE_CURVE_SLOW_START &&
           p->arp_glide_on <= 1u && p->gate_mode <= NOTE_OUTPUT_RETRIGGER &&
           p->retrigger_us >= NOTE_OUTPUT_LOW_MIN_US && p->retrigger_us <= NOTE_OUTPUT_LOW_MAX_US &&
           p->arp_mode < ARP_MODE_COUNT && p->chord_type < ARP_CHORD_COUNT &&
           p->key < ARP_KEY_COUNT && p->scale < ARP_SCALE_COUNT &&
           p->voicing < ARP_VOICING_COUNT && p->out_of_scale < ARP_OOS_COUNT &&
           p->order < ARP_PATTERN_COUNT && p->step < ARP_RATE_COUNT &&
           p->octaves >= 1u && p->octaves <= ARP_MAX_OCTAVES &&
           p->gate_length >= ARP_GATE_LENGTH_STEP && p->gate_length <= ARP_GATE_LENGTH_MAX &&
           p->gate_length % ARP_GATE_LENGTH_STEP == 0 && p->accent_mode < ACCENT_MODE_COUNT &&
           p->accent_level <= ACCENT_LEVEL_MAX && p->accent_level % ACCENT_LEVEL_STEP == 0 &&
           name_valid(p->rhythm_name);
}

static void encode(uint8_t *record, const preset_t *p)
{
    memset(record, 0, RECORD_SIZE);
    record[0] = p->assign_source;
    record[1] = p->assign_cc;
    record[2] = p->assign_smooth;
    record[3] = p->glide_mode;
    record[4] = p->glide_rate_mode;
    record[5] = p->glide_curve;
    record[6] = p->arp_glide_on;
    record[7] = p->gate_mode;
    record[8] = p->arp_mode;
    record[9] = p->chord_type;
    record[10] = p->key;
    record[11] = p->scale;
    record[12] = p->voicing;
    record[13] = p->out_of_scale;
    record[14] = p->order;
    record[15] = p->step;
    record[16] = p->octaves;
    record[17] = p->gate_length;
    record[18] = p->accent_mode;
    record[19] = p->accent_level;
    put_u32(record + RECORD_RETRIGGER, p->retrigger_us);
    memcpy(record + RECORD_RHYTHM, p->rhythm_name, strlen(p->rhythm_name));
}

static bool decode(const uint8_t *record, preset_t *p)
{
    *p = (preset_t){
        .assign_source = record[0],
        .assign_cc = record[1],
        .assign_smooth = record[2],
        .glide_mode = record[3],
        .glide_rate_mode = record[4],
        .glide_curve = record[5],
        .arp_glide_on = record[6],
        .gate_mode = record[7],
        .arp_mode = record[8],
        .chord_type = record[9],
        .key = record[10],
        .scale = record[11],
        .voicing = record[12],
        .out_of_scale = record[13],
        .order = record[14],
        .step = record[15],
        .octaves = record[16],
        .gate_length = record[17],
        .accent_mode = record[18],
        .accent_level = record[19],
        .retrigger_us = get_u32(record + RECORD_RETRIGGER)
    };
    memcpy(p->rhythm_name, record + RECORD_RHYTHM, PRESET_NAME_MAX);
    return preset_valid(p);
}

static unsigned resolve_rhythm(const char *name)
{
    for (unsigned id = 0; id < RHYTHM_COUNT; ++id) {
        if (strcmp(rhythm_preset((rhythm_id_t)id)->name, name) == 0) return id;
    }
    return RHYTHM_COUNT;
}

static preset_result_t read_bank(const preset_store_t *store, unsigned bank, snapshot_t *snapshot)
{
    store->read(store->context, bank, DATA_PAGES, snapshot->bytes);
    if (get_u32(snapshot->bytes) != PRESET_COMMIT) return PRESET_EMPTY;

    store->read(store->context, bank, 0, snapshot->bytes);
    const uint8_t *data = snapshot->bytes;
    if (get_u32(data + HEADER_MAGIC) != PRESET_MAGIC) return PRESET_CORRUPT;
    if (get_u32(data + HEADER_VERSION) != PRESET_VERSION) return PRESET_UNSUPPORTED;
    if (get_u32(data + HEADER_LENGTH) != DATA_LENGTH || data[HEADER_USED] == 0)
        return PRESET_CORRUPT;
    for (unsigned page = 1; page < DATA_PAGES; ++page)
        store->read(store->context, bank, page, snapshot->bytes + page * PRESET_PAGE_SIZE);
    if (get_u32(data + HEADER_CRC) != snapshot_crc(snapshot)) return PRESET_CORRUPT;
    return PRESET_OK;
}

static preset_result_t latest(const preset_store_t *store, snapshot_t *snapshot,
                              unsigned *bank, bool *unsupported)
{
    preset_result_t a = read_bank(store, 0, snapshot);
    uint32_t first_generation = a == PRESET_OK ?
        get_u32(snapshot->bytes + HEADER_GENERATION) : 0;
    preset_result_t b = read_bank(store, 1, snapshot);
    *unsupported = a == PRESET_UNSUPPORTED || b == PRESET_UNSUPPORTED;
    *bank = 0;
    if (b == PRESET_OK) {
        /* 符号なしの差で世代番号の周回を扱う。 */
        uint32_t difference = get_u32(snapshot->bytes + HEADER_GENERATION) - first_generation;
        if (a != PRESET_OK || (difference != 0 && difference < 0x80000000u)) {
            *bank = 1;
            return PRESET_OK;
        }
    }
    /* スタックに2世代を置かず、Aが最新なら選び直す。 */
    if (a == PRESET_OK) return read_bank(store, 0, snapshot);
    if (*unsupported) return PRESET_UNSUPPORTED;
    return a == PRESET_CORRUPT || b == PRESET_CORRUPT ? PRESET_CORRUPT : PRESET_EMPTY;
}

static bool program_verified(const preset_store_t *store, unsigned bank, unsigned page,
                             const uint8_t *data)
{
    uint8_t readback[PRESET_PAGE_SIZE];
    if (!store->program(store->context, bank, page, data)) return false;
    store->read(store->context, bank, page, readback);
    return memcmp(data, readback, sizeof(readback)) == 0;
}

preset_result_t preset_save_guarded(const preset_store_t *store, unsigned slot, bool stopped,
                                    const preset_t *preset, preset_write_allowed_t allowed,
                                    void *context)
{
    if (!stopped) return PRESET_BUSY;
    if (slot < 1u || slot > PRESET_SLOT_COUNT || !preset_valid(preset)) return PRESET_INVALID;
    if (resolve_rhythm(preset->rhythm_name) == RHYTHM_COUNT) return PRESET_RHYTHM_MISSING;

    snapshot_t snapshot;
    unsigned bank;
    bool unsupported;
    preset_result_t result = latest(store, &snapshot, &bank, &unsupported);
    if (unsupported) return PRESET_UNSUPPORTED;
    if (result == PRESET_CORRUPT) return result;

    uint32_t generation = 0;
    if (result == PRESET_OK) {
        generation = get_u32(snapshot.bytes + HEADER_GENERATION);
        bank ^= 1u;
    } else {
        memset(snapshot.bytes, 0, sizeof(snapshot.bytes));
    }
    uint8_t encoded[RECORD_SIZE];
    encode(encoded, preset);
    uint8_t *data = snapshot.bytes;
    uint8_t *record = data + HEADER_SIZE + (slot - 1u) * RECORD_SIZE;
    uint8_t mask = (uint8_t)(1u << (slot - 1u));
    if ((data[HEADER_USED] & mask) && memcmp(record, encoded, sizeof(encoded)) == 0)
        return !allowed || allowed(context) ? PRESET_OK : PRESET_BUSY;

    memcpy(record, encoded, sizeof(encoded));
    data[HEADER_USED] |= mask;
    put_u32(data + HEADER_MAGIC, PRESET_MAGIC);
    put_u32(data + HEADER_VERSION, PRESET_VERSION);
    put_u32(data + HEADER_LENGTH, DATA_LENGTH);
    put_u32(data + HEADER_GENERATION, generation + 1u);
    put_u32(data + HEADER_CRC, snapshot_crc(&snapshot));
    if (allowed && !allowed(context)) return PRESET_BUSY;
    if (!store->erase(store->context, bank)) return PRESET_IO_ERROR;
    for (unsigned page = 0; page < DATA_PAGES; ++page) {
        if (!program_verified(store, bank, page, data + page * PRESET_PAGE_SIZE)) return PRESET_IO_ERROR;
    }

    /* 全データを照合してから完了印を書き、旧世代は残す。 */
    memset(data, 0xff, PRESET_PAGE_SIZE);
    put_u32(data, PRESET_COMMIT);
    return program_verified(store, bank, DATA_PAGES, data) ? PRESET_OK : PRESET_IO_ERROR;
}

preset_result_t preset_save(const preset_store_t *store, unsigned slot, bool stopped,
                            const preset_t *preset)
{
    return preset_save_guarded(store, slot, stopped, preset, NULL, NULL);
}

preset_result_t preset_catalog(const preset_store_t *store, uint8_t *used)
{
    snapshot_t snapshot;
    unsigned bank;
    bool unsupported;
    preset_result_t result = latest(store, &snapshot, &bank, &unsupported);
    *used = result == PRESET_OK ? snapshot.bytes[HEADER_USED] : 0;
    return result;
}

preset_result_t preset_load(const preset_store_t *store, unsigned slot, bool stopped,
                            preset_t *preset, unsigned *rhythm_id)
{
    if (!stopped) return PRESET_BUSY;
    if (slot < 1u || slot > PRESET_SLOT_COUNT) return PRESET_INVALID;
    snapshot_t snapshot;
    unsigned bank;
    bool unsupported;
    preset_result_t result = latest(store, &snapshot, &bank, &unsupported);
    if (result != PRESET_OK) return result;
    if (!(snapshot.bytes[HEADER_USED] & (1u << (slot - 1u)))) return PRESET_EMPTY;

    preset_t candidate;
    if (!decode(snapshot.bytes + HEADER_SIZE + (slot - 1u) * RECORD_SIZE, &candidate))
        return PRESET_INVALID;
    unsigned id = resolve_rhythm(candidate.rhythm_name);
    if (id == RHYTHM_COUNT) return PRESET_RHYTHM_MISSING;
    *preset = candidate;
    *rhythm_id = id;
    return PRESET_OK;
}
