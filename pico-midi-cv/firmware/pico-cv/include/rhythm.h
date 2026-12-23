/* ARPのリズムプリセットとステップ参照。 */
#ifndef RHYTHM_H
#define RHYTHM_H

#include <stdint.h>
#include "rhythm_count.h"

typedef enum {
    RHYTHM_STRAIGHT, RHYTHM_PULSE, RHYTHM_OFFBEAT, RHYTHM_DOUBLE, RHYTHM_TRIPLE,
    RHYTHM_ACID_1, RHYTHM_ACID_2, RHYTHM_ACID_3, RHYTHM_ACID_4,
    RHYTHM_PSY_1, RHYTHM_PSY_2, RHYTHM_PSY_3,
    RHYTHM_METAL_1, RHYTHM_METAL_2, RHYTHM_METAL_3,
    RHYTHM_SLIDE_1, RHYTHM_SLIDE_2, RHYTHM_SLIDE_3, RHYTHM_SLIDE_4,
    RHYTHM_ACCENT_1, RHYTHM_ACCENT_2, RHYTHM_ACCENT_3, RHYTHM_ACCENT_4, RHYTHM_ACCENT_5
} rhythm_id_t;

typedef enum { RHYTHM_NOTE, RHYTHM_TIE, RHYTHM_REST } rhythm_step_t;

enum { RHYTHM_ATTR_SLIDE = 1u << 0, RHYTHM_ATTR_ACCENT = 1u << 1 };

typedef struct {
    const char *name;
    const uint8_t *steps;
    uint8_t length;
    const uint8_t *attributes;
} rhythm_preset_t;

/* 有効なプリセットを参照する。範囲外はSTRAIGHT。 */
const rhythm_preset_t *rhythm_preset(rhythm_id_t id);
/* 周期内のステップを返す。 */
rhythm_step_t rhythm_step(const rhythm_preset_t *preset, unsigned index);
/* NOTEに付加された属性を返す。 */
uint8_t rhythm_attributes(const rhythm_preset_t *preset, unsigned index);
/* NOTE自身と直後のTIEの合計長。NOTE以外では0。 */
unsigned rhythm_note_length(const rhythm_preset_t *preset, unsigned index);

#endif
