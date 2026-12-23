/* USBパケットの受理条件とTRSパーサーとのイベントの一致を検証する。 */
#include <assert.h>

#include "usb_midi_packet.h"

int main(void)
{
    midi_parser_t parser;
    midi_parser_init(&parser);
    midi_event_t realtime;
    assert(!midi_parser_process_byte(&parser, 0x95, &realtime));
    assert(!midi_parser_process_byte(&parser, 60, &realtime));
    const uint8_t statuses[] = {0xF8, 0xFA, 0xFB, 0xFC};
    for (unsigned i = 0; i < sizeof statuses; ++i) {
        uint8_t packet[] = {0x0F, statuses[i], 0, 0};
        midi_event_t usb;
        assert(midi_parser_process_byte(&parser, statuses[i], &realtime));
        assert((unsigned)realtime.type == MIDI_EVENT_CLOCK + i &&
               midi_event_is_realtime(realtime.type));
        assert(usb_midi_packet_decode(packet, &usb) && usb.type == realtime.type);
        packet[0] = 0x1F;
        assert(!usb_midi_packet_decode(packet, &usb));
    }
    assert(!midi_parser_process_byte(&parser, 0xFE, &realtime));
    assert(midi_parser_process_byte(&parser, 100, &realtime));
    assert(realtime.type == MIDI_EVENT_NOTE_ON && realtime.channel == 5 && realtime.data1 == 60);
    assert(!midi_parser_process_byte(&parser, 61, &realtime));
    assert(midi_parser_process_byte(&parser, 100, &realtime) && realtime.data1 == 61);
    static const uint8_t valid[][4] = {
        {0x09, 0x90, 60, 100}, {0x09, 0x9F, 127, 0},
        {0x08, 0x80, 60, 0}, {0x0B, 0xBF, 1, 64},
        {0x0B, 0xB0, 120, 0}, {0x0B, 0xB0, 123, 0},
        {0x0E, 0xE0, 0, 0}, {0x0E, 0xE5, 0, 64},
        {0x0E, 0xEF, 127, 127},
    };
    for (unsigned i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        midi_event_t trs, usb;
        midi_parser_init(&parser);
        assert(!midi_parser_process_byte(&parser, valid[i][1], &trs));
        assert(!midi_parser_process_byte(&parser, valid[i][2], &trs));
        assert(midi_parser_process_byte(&parser, valid[i][3], &trs));
        assert(usb_midi_packet_decode(valid[i], &usb));
        assert(trs.type == usb.type);
        assert(trs.channel == usb.channel);
        assert(trs.data1 == usb.data1);
        assert(trs.data2 == usb.data2);
        assert(trs.value14 == usb.value14);
    }

    static const uint8_t invalid[][4] = {
        {0x19, 0x90, 60, 100}, {0x09, 0x80, 60, 0},
        {0x09, 0x70, 60, 1}, {0x09, 0x90, 128, 1},
        {0x0B, 0xB0, 1, 255}, {0x0E, 0xE0, 0, 128},
        {0x0C, 0xC0, 0, 0}, {0x0A, 0xA0, 60, 1},
        {0x04, 0xF0, 1, 2}, {0x0F, 0xFE, 0, 0}, {0x0F, 0xFF, 0, 0},
        {0x00, 0x00, 0, 0},
    };
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        midi_event_t event = { MIDI_EVENT_NOTE_ON, 3u, 60u, 64u, 0u };
        assert(!usb_midi_packet_decode(invalid[i], &event));
        assert(event.type == MIDI_EVENT_NOTE_ON && event.channel == 3u &&
               event.data1 == 60u && event.data2 == 64u && event.value14 == 0u);
    }
    return 0;
}
