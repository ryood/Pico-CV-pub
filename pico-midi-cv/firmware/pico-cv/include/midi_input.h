/* 実行時の入力選択と停止後の受信破棄を管理する。 */
#ifndef MIDI_INPUT_H
#define MIDI_INPUT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MIDI_INPUT_TRS = 0,
    MIDI_INPUT_USB = 1,
    MIDI_INPUT_MERGE = 2,
} midi_input_source_t;

typedef struct {
    midi_input_source_t source;
    bool discarding;
    uint8_t merge_discard_mask;
} midi_input_t;

/* 入力変更か選択中のUSBの喪失で、停止と次の受信破棄を要求する。 */
bool midi_input_update(midi_input_t *input, uint32_t requested, bool usb_lost);
/* 選択中の入力を空にした時点で破棄を終了する。 */
void midi_input_discard_selected(midi_input_t *input);
void midi_input_drained(midi_input_t *input, midi_input_source_t source);

static inline bool midi_input_is_port(midi_input_source_t source)
{
    return source == MIDI_INPUT_TRS || source == MIDI_INPUT_USB;
}

/* 選択中で、切替時のキュー破棄が済んだ入力だけを通す。 */
static inline bool midi_input_accepts(const midi_input_t *input, midi_input_source_t source)
{
    if (!midi_input_is_port(source)) return false;
    if (input->source == MIDI_INPUT_MERGE)
        return !(input->merge_discard_mask & (1u << (unsigned)source));
    return input->source == source && !input->discarding;
}

/* 保存を妨げる破棄待ち。未接続USBはMERGEのTRSを妨げない。 */
bool midi_input_storage_draining(const midi_input_t *input, bool usb_ready);

/* 各ポートを同じ上限まで処理する。MERGEでは交互に試す。 */
typedef bool (*midi_input_poll_one_t)(void *context, midi_input_source_t port);
void midi_input_poll_pair(const midi_input_t *input, unsigned budget,
                          midi_input_poll_one_t poll_one, void *context);

#endif
