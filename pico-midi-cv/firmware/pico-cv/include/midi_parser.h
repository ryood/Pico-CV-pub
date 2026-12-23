#ifndef MIDI_PARSER_H
#define MIDI_PARSER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MIDI_EVENT_NONE = 0,
    MIDI_EVENT_NOTE_OFF,
    MIDI_EVENT_NOTE_ON,
    MIDI_EVENT_CONTROL_CHANGE,
    MIDI_EVENT_PITCH_BEND,
    MIDI_EVENT_CLOCK,
    MIDI_EVENT_START,
    MIDI_EVENT_CONTINUE,
    MIDI_EVENT_STOP,
} midi_event_type_t;

typedef struct {
    midi_event_type_t type;
    uint8_t channel;
    uint8_t data1;
    uint8_t data2;
    uint16_t value14;
} midi_event_t;

/* 対象のReal-Timeバイトをチャンネル非依存のイベントに変換する。 */
bool midi_realtime_decode(uint8_t status, midi_event_t *event);
static inline bool midi_event_is_realtime(midi_event_type_t type)
{
    return type >= MIDI_EVENT_CLOCK && type <= MIDI_EVENT_STOP;
}

typedef struct {
    uint8_t running_status;
    uint8_t data[2];
    uint8_t data_count;
} midi_parser_t;

void midi_parser_init(midi_parser_t *parser);
bool midi_parser_process_byte(midi_parser_t *parser, uint8_t byte,
                              midi_event_t *event);

#endif
