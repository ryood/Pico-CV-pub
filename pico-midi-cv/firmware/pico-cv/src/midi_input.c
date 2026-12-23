/* 入力選択と、停止後に演奏を再開できる条件を管理する。 */
#include "midi_input.h"

bool midi_input_update(midi_input_t *input, uint32_t requested, bool usb_lost)
{
    midi_input_source_t source = requested <= MIDI_INPUT_MERGE ? (midi_input_source_t)requested : MIDI_INPUT_TRS;
    if (input->source == MIDI_INPUT_MERGE && source == MIDI_INPUT_MERGE) {
        if (usb_lost) {
            input->merge_discard_mask |= 1u << MIDI_INPUT_USB;
            input->discarding = true;
        }
        /* MERGEのUSB喪失はポート限定。演奏側の部分停止への接続は後続工程。 */
        return false;
    }
    if (input->source == source && !(usb_lost && source == MIDI_INPUT_USB)) {
        return false;
    }

    input->source = source;
    midi_input_discard_selected(input);
    return true;
}

void midi_input_discard_selected(midi_input_t *input)
{
    input->discarding = true;
    input->merge_discard_mask = input->source == MIDI_INPUT_MERGE ? 3u : 0u;
}

void midi_input_drained(midi_input_t *input, midi_input_source_t source)
{
    if (input->source == MIDI_INPUT_MERGE && midi_input_is_port(source)) {
        input->merge_discard_mask &= (uint8_t)~(1u << (unsigned)source);
        input->discarding = input->merge_discard_mask != 0;
    } else if (input->source == source) {
        input->discarding = false;
    }
}

void midi_input_poll_pair(const midi_input_t *input, unsigned budget,
                          midi_input_poll_one_t poll_one, void *context)
{
    if (input->source != MIDI_INPUT_MERGE) {
        for (unsigned i = 0; i < budget && poll_one(context, MIDI_INPUT_TRS); ++i) {}
        for (unsigned i = 0; i < budget && poll_one(context, MIDI_INPUT_USB); ++i) {}
        return;
    }
    bool trs = true, usb = true;
    for (unsigned i = 0; i < budget && (trs || usb); ++i) {
        if (trs) trs = poll_one(context, MIDI_INPUT_TRS);
        if (usb) usb = poll_one(context, MIDI_INPUT_USB);
    }
}

bool midi_input_storage_draining(const midi_input_t *input, bool usb_ready)
{
    if (input->source != MIDI_INPUT_MERGE) return input->discarding;
    return !midi_input_accepts(input, MIDI_INPUT_TRS) ||
           (usb_ready && !midi_input_accepts(input, MIDI_INPUT_USB));
}
