/* USB-MIDI 1.0イベントパケットを検証し、演奏用イベントに変換する。 */
#include "usb_midi_packet.h"

bool usb_midi_packet_decode(const uint8_t packet[4], midi_event_t *event)
{
    uint8_t cin = packet[0];
    uint8_t status = packet[1];
    uint8_t data1 = packet[2];
    uint8_t data2 = packet[3];

    if (cin == 0x0F) return midi_realtime_decode(status, event);

    /* ケーブル0の3バイトChannel Voiceだけを受け付ける。 */
    if (cin != status >> 4 || data1 > 127u || data2 > 127u) {
        return false;
    }

    midi_event_type_t type;
    uint16_t value14 = 0u;
    switch (cin) {
    case 0x8:
        type = MIDI_EVENT_NOTE_OFF;
        break;
    case 0x9:
        type = data2 == 0u ? MIDI_EVENT_NOTE_OFF : MIDI_EVENT_NOTE_ON;
        break;
    case 0xB:
        type = MIDI_EVENT_CONTROL_CHANGE;
        break;
    case 0xE:
        type = MIDI_EVENT_PITCH_BEND;
        value14 = (uint16_t)(((uint16_t)data2 << 7) | data1);
        break;
    default:
        return false;
    }

    *event = (midi_event_t){type, status & 0x0Fu, data1, data2, value14};
    return true;
}
