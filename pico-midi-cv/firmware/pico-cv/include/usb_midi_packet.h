/* USB-MIDI 1.0イベントパケットと共通MIDIイベントの境界。 */
#ifndef USB_MIDI_PACKET_H
#define USB_MIDI_PACKET_H

#include "midi_parser.h"

/* ケーブル0の対応メッセージを変換する。不正・未対応時はeventを変更しない。 */
bool usb_midi_packet_decode(const uint8_t packet[4], midi_event_t *event);

#endif
