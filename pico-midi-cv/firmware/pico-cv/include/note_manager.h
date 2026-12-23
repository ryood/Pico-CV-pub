/* MIDIノートの押下順をLast Note Priorityで管理する公開API。 */
#ifndef NOTE_MANAGER_H
#define NOTE_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "midi_input.h"

#define MIDI_NOTE_COUNT 128u

/* 押鍵順と入力元を保ったHOLD用のスナップショット。 */
typedef struct {
    uint8_t keys[2u * MIDI_NOTE_COUNT];
    size_t count;
} note_press_list_t;

void note_manager_snapshot(note_press_list_t *list);
size_t note_press_project(const note_press_list_t *list, uint8_t *notes);
size_t note_press_clear_source(note_press_list_t *list, midi_input_source_t source);
bool note_press_origin(const note_press_list_t *list, uint8_t note, midi_input_source_t *origin);
bool note_manager_origin(uint8_t note, midi_input_source_t *origin);

/* 押下状態を空にして初期化する。 */
void note_manager_init(void);

/* 有効なNote Onを反映する。重複ノートも正常処理としてtrueを返す。 */
bool note_manager_note_on(uint8_t note);

/* 保持中のノートを削除した場合だけtrueを返す。 */
bool note_manager_note_off(uint8_t note);

/* 入力元を区別して更新し、音程一覧は各音の最新の押鍵順で返す。 */
bool note_manager_note_on_from(midi_input_source_t source, uint8_t note);
bool note_manager_note_off_from(midi_input_source_t source, uint8_t note);
/* 指定した入力元だけ解除し、削除した押鍵数を返す。 */
size_t note_manager_clear_source(midi_input_source_t source);

/* すべての押下状態を解除する。 */
void note_manager_clear(void);

/* 1音以上のノートを保持している場合にtrueを返す。 */
bool note_manager_has_active_notes(void);

/* 保持中のノート数を返す。 */
size_t note_manager_active_count(void);
/* 物理押鍵の順序付き一覧。次の押鍵更新まで読み取り専用で参照できる。 */
const uint8_t *note_manager_active_notes(void);

/* current noteを出力し、ノートがない場合や出力先がNULLならfalseを返す。 */
bool note_manager_current_note(uint8_t *note);

/* 指定方向の次音を返す。端を越える場合は反対端へ折り返す。 */
bool note_manager_next_pitch(uint8_t after, bool descending, uint8_t *note, bool *wrapped);
/* 指定されたノート集合に同じ音程順の選音規則を適用する。 */
bool note_list_next_pitch(const uint8_t *notes, size_t count, uint8_t after,
                          bool descending, uint8_t *note, bool *wrapped);
/* 押鍵順の添字から保持音を得る。範囲外の添字にはfalseを返す。 */
bool note_manager_note_at(size_t index, uint8_t *note);
/* 保持音の押鍵順を返す。未保持なら現在の保持数を返す。 */
size_t note_manager_index_of(uint8_t note);

#endif
