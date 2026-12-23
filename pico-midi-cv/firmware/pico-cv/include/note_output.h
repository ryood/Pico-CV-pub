/* 選択済みノートのGateとPitch CVを管理する。 */
#ifndef NOTE_OUTPUT_H
#define NOTE_OUTPUT_H

#include <stdbool.h>
#include <stdint.h>
#include "glide.h"

#define NOTE_OUTPUT_LEGATO 0u
#define NOTE_OUTPUT_RETRIGGER 1u
#define NOTE_OUTPUT_LOW_MIN_US 100u
#define NOTE_OUTPUT_LOW_MAX_US 100000u

typedef struct {
    bool gate_high;
    bool pending;
    uint64_t deadline_us;
    glide_t glide;
} note_output_t;

typedef struct {
    bool pitch_changed;
    uint8_t note;
    bool gate_changed;
    bool gate_high;
    bool slide; /* Gateを維持したARPのPitch接続。 */
} note_output_action_t;

/* Gate、再立ち上げ予約、起動時のPitch状態を初期化する。 */
void note_output_init(note_output_t *state, const pitch_cv_config_t *config);

/* 0～127の選択済みノートを発音する。pitch_changedはPitch更新要求。
 * 停止中はPitch選択を要求した場合だけHighへ遷移する。
 * 発音中はretrigger要求時にLowへ遷移する。
 * Low時間は100～100000usへ制限し、予約済みの期限は維持する。
 */
note_output_action_t note_output_select(note_output_t *state, uint8_t note,
    bool pitch_changed, bool retrigger, uint32_t low_us, uint64_t now_us);

/* ARPのパルス終了。Gateを下げ、進行中の補間は維持する。 */
note_output_action_t note_output_end_pulse(note_output_t *state, uint16_t bend);

/* Pitchを保持し、Gate Lowと再立ち上げ予約の取消を行う。 */
note_output_action_t note_output_stop(note_output_t *state, uint16_t bend);

/* 単調増加するus時刻で期限を確認し、必要ならGate Highを要求する。 */
note_output_action_t note_output_poll(note_output_t *state, uint64_t now_us);

/* Gate LOW指示を出力してから、発音指示のノートを選択する。
 * 返されたPitch変更は直ちにDACへ送る。
 */
glide_output_t note_output_select_pitch(note_output_t *state, uint8_t note,
    bool overlap, uint32_t mode, uint32_t time_ms, uint32_t rate_mode,
    uint32_t curve, uint16_t bend, uint64_t now_us);

/* ARPの発音。LEGATOの重なりはなく、同じ目標への補間は継続する。 */
glide_output_t note_output_select_arp_pitch(note_output_t *state, uint8_t note,
    uint32_t mode, uint32_t time_ms, uint32_t rate_mode, uint32_t curve,
    uint16_t bend, uint64_t now_us);

/* 通常周期の更新。forceはBend受信やGate HIGH直前にも使用する。 */
glide_output_t note_output_update_pitch(note_output_t *state, uint16_t bend,
    uint64_t now_us, bool force);

/* 出力保護用。候補だけを計算し、DAC出力が確定した場合に採用する。 */
glide_output_t note_output_prepare_pitch(const note_output_t *state, glide_t *candidate,
    uint16_t bend, uint64_t now_us, bool force);
void note_output_commit_pitch(note_output_t *state, const glide_t *candidate);

/* 停止後、保持DAC値を中央Bend時のPitch基準にする。基準なしなら何もしない。 */
void note_output_center_stopped_pitch(note_output_t *state);

/* Bendレンジを更新する。即時出力が必要な場合はforceでPitchを更新する。 */
void note_output_set_bend_range(note_output_t *state, float semitones);

/* 補間完了後やRetrigger LOW中も、選択音を再生中ならtrue。 */
static inline bool note_output_is_playing(const note_output_t *state)
{
    return state->glide.active;
}

#endif
