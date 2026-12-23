#include <stddef.h>

#include "midi_parser.h"

bool midi_realtime_decode(uint8_t status, midi_event_t *event)
{
    midi_event_type_t type;
    switch (status) {
    case 0xF8: type = MIDI_EVENT_CLOCK; break;
    case 0xFA: type = MIDI_EVENT_START; break;
    case 0xFB: type = MIDI_EVENT_CONTINUE; break;
    case 0xFC: type = MIDI_EVENT_STOP; break;
    default: return false;
    }
    *event = (midi_event_t){.type = type};
    return true;
}

static void midi_parser_clear_message(midi_parser_t *parser)
{
    parser->running_status = 0;
    parser->data_count = 0;
}

void midi_parser_init(midi_parser_t *parser)
{
    if (parser == NULL) {
        return;
    }

    midi_parser_clear_message(parser);
    parser->data[0] = 0;
    parser->data[1] = 0;
}

bool midi_parser_process_byte(midi_parser_t *parser, uint8_t byte,
                              midi_event_t *event)
{
    uint8_t message_type;

    if (parser == NULL || event == NULL) {
        return false;
    }

    event->type = MIDI_EVENT_NONE;

    /* Real-Time messages can occur between data bytes and do not affect state. */
    if (byte >= 0xF8) {
        return midi_realtime_decode(byte, event);
    }

    if ((byte & 0x80u) != 0u) {
        message_type = byte & 0xF0u;

        if (byte < 0xF0 &&
            (message_type == 0x80 || message_type == 0x90 ||
             message_type == 0xB0 || message_type == 0xE0)) {
            parser->running_status = byte;
            parser->data_count = 0;
            return false;
        }

        /*
         * System Common, SysEx, and unsupported channel messages must cancel
         * running status so later data bytes cannot be interpreted incorrectly.
         */
        midi_parser_clear_message(parser);
        return false;
    }

    if (parser->running_status == 0) {
        return false;
    }

    parser->data[parser->data_count++] = byte;
    if (parser->data_count < 2) {
        return false;
    }

    message_type = parser->running_status & 0xF0u;
    event->channel = parser->running_status & 0x0Fu;
    event->data1 = parser->data[0];
    event->data2 = parser->data[1];
    event->value14 = 0;
    parser->data_count = 0;

    switch (message_type) {
    case 0x80:
        event->type = MIDI_EVENT_NOTE_OFF;
        break;

    case 0x90:
        event->type = event->data2 == 0 ? MIDI_EVENT_NOTE_OFF
                                        : MIDI_EVENT_NOTE_ON;
        break;

    case 0xB0:
        event->type = MIDI_EVENT_CONTROL_CHANGE;
        break;

    case 0xE0:
        event->type = MIDI_EVENT_PITCH_BEND;
        event->value14 =
            (uint16_t)event->data1 | ((uint16_t)event->data2 << 7);
        break;

    default:
        midi_parser_clear_message(parser);
        return false;
    }

    return true;
}
