/* リズムプリセットと、NOTEから連続するTIEの参照。 */
#include "rhythm.h"
#include "rhythm_data.inc"

_Static_assert(sizeof presets / sizeof presets[0] == RHYTHM_COUNT, "Rhythm table count");

const rhythm_preset_t *rhythm_preset(rhythm_id_t id)
{
    return &presets[(unsigned)id < RHYTHM_COUNT ? id : RHYTHM_STRAIGHT];
}

rhythm_step_t rhythm_step(const rhythm_preset_t *preset, unsigned index)
{
    return (rhythm_step_t)preset->steps[index % preset->length];
}

uint8_t rhythm_attributes(const rhythm_preset_t *preset, unsigned index)
{
    if (!preset->attributes || rhythm_step(preset, index) != RHYTHM_NOTE) return 0;
    return preset->attributes[index % preset->length];
}

unsigned rhythm_note_length(const rhythm_preset_t *preset, unsigned index)
{
    index %= preset->length;
    if (rhythm_step(preset, index) != RHYTHM_NOTE) return 0;
    unsigned length = 1;
    /* 周期をまたぐTIEも、次のNOTEに戻る手前で探索を終える。 */
    while (length < preset->length && rhythm_step(preset, index + length) == RHYTHM_TIE)
        ++length;
    return length;
}
