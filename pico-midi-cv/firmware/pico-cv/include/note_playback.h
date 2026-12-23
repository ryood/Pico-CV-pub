/* 通常演奏の物理押鍵イベントを選音・発音指示に変換する。 */
#ifndef NOTE_PLAYBACK_H
#define NOTE_PLAYBACK_H
#include "midi_input.h"

#include "note_output.h"

/* 物理押鍵とGate出力を初期化する。 */
void note_playback_init(note_output_t *output, const pitch_cv_config_t *config);

/* Last Noteを選び、新規の重ね押鍵時のみRetriggerを要求する。 */
note_output_action_t note_playback_on(note_output_t *output, uint8_t note,
    uint32_t mode, uint32_t low_us, uint64_t now_us);
note_output_action_t note_playback_on_from(midi_input_source_t origin, note_output_t *output, uint8_t note,
    uint32_t mode, uint32_t low_us, uint64_t now_us);

/* 優先音の離鍵で残存音へ復帰し、全解除時に発音を停止する。 */
note_output_action_t note_playback_off(note_output_t *output, uint8_t note, uint16_t bend);
note_output_action_t note_playback_off_from(midi_input_source_t origin, note_output_t *output, uint8_t note, uint16_t bend);

/* 全押鍵を解除し、Gateと再立ち上げ予約を停止する。 */
/* 指定入力元の押鍵と失効した再発音予約を解除する。 */
note_output_action_t note_playback_release_source(note_output_t *output,
    midi_input_source_t origin, uint16_t bend);

note_output_action_t note_playback_clear(note_output_t *output, uint16_t bend);

/* 保存可否の判定に使う。物理押鍵・再生・Gate・再立ち上げ予約がすべて停止中ならtrue。 */
bool note_playback_is_stopped(const note_output_t *output);

#endif
