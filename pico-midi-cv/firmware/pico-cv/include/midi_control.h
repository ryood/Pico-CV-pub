/* MIDI受信設定とAssign CV、設定変更時の安全な解除を管理する。 */
#ifndef MIDI_CONTROL_H
#define MIDI_CONTROL_H
#include "midi_parser.h"
#include "note_output.h"
#include "midi_input.h"

#define ASSIGN_CC1 0u
#define ASSIGN_CC 1u
#define ASSIGN_VELOCITY 2u
#define ASSIGN_OFF 3u

typedef enum { ACCENT_OFF, ACCENT_ADD, ACCENT_SCALED, ACCENT_MODE_COUNT } accent_mode_t;
#define ACCENT_LEVEL_MAX 100u
#define ACCENT_LEVEL_STEP 5u
#define ACCENT_LEVEL_DEFAULT 25u

#define ASSIGN_IIR_OFF 0u
#define ASSIGN_IIR_10_MS 1u
#define ASSIGN_IIR_20_MS 2u
#define ASSIGN_IIR_30_MS 3u
#define ASSIGN_IIR_50_MS 4u
#define ASSIGN_IIR_100_MS 5u
#define ASSIGN_IIR_PERIOD_US 1000u

typedef struct {
    uint32_t bend_range;
    uint32_t channel; /* UI表記の1～16。 */
    uint32_t assign_source;
    uint32_t assign_cc;
} midi_control_settings_t;

typedef struct {
    midi_control_settings_t settings;
    uint16_t bend;
    uint8_t assign_value;
    uint8_t mod_value; /* 表示用のCC1。受信チャンネル変更時に0へ戻す。 */
    uint32_t assign_iir_mode;
    uint32_t assign_filtered_q16;
    uint16_t port_bend[2];
    uint8_t port_assign[2], port_mod[2], assign_valid;
    midi_input_source_t assign_origin, mod_origin;
} midi_control_t;

typedef struct {
    note_output_action_t note;
    glide_output_t pitch;
} midi_control_action_t;

/* 初期値はrange=2、channel=1、CC1、対象CC=1、Bend中央、Assign値0。 */
void midi_control_init(midi_control_t *state);
/* RAM/UIで共用するMIDI設定の正規化。 */
midi_control_settings_t midi_control_validate(midi_control_settings_t requested);
/* PANIC/選択ChannelのCC120共用。Pitch出力・Bend・設定を保持して停止する。 */
note_output_action_t midi_control_panic(midi_control_t *state,
    note_output_t *notes);
/* 入力切替・USB喪失時はPitch DAC値を保持し、Bendを中央化して停止する。 */
note_output_action_t midi_control_stop_input(midi_control_t *state,
    note_output_t *notes);
/* Channel選別後のCC120だけに反応する停止入口。 */
bool midi_control_all_sound_off(midi_control_t *state, const midi_event_t *event,
    note_output_t *notes, note_output_action_t *action);
/* 不正range→2、channel→1、source→CC1、CC番号→1へ正規化する。
 * Channel変更は全解除しDAC保持、他の変更は採用仕様どおり即時反映。
 * 同時変更はChannel解除を優先する。返却したGate/Pitch変更を直ちに出力する。
 */
midi_control_action_t midi_control_apply(midi_control_t *state,
    midi_control_settings_t requested, note_output_t *notes,
    uint64_t now_us);
/* parser後の共通入口。対象ChannelだけBend/Assign/表示用CC1を保存しtrueを返す。
 * Note/Gate/CC120/CC123の処理はtrueの場合だけ呼出側で行う。
 */
bool midi_control_receive(midi_control_t *state, const midi_event_t *event);
/* MERGE用の制御値。Bendの適用先は選音側が決める。 */
bool midi_control_receive_from(midi_control_t *state, midi_input_source_t origin,
                               const midi_event_t *event);
void midi_control_release_source(midi_control_t *state, midi_input_source_t origin);
/* 7bit値を丸めてProto-Aの0～4095へ換算。範囲外は127へ制限。 */
uint16_t midi_control_assign_code(uint32_t value);
/* 出力を保持して試聴条件を切り替える。OFFとCC1以外は即時出力。 */
void midi_control_assign_set_iir(midi_control_t *state, uint32_t mode);
/* 1 msごとに呼び、最後に受信したCC1の目標へ出力を近づける。 */
void midi_control_assign_tick(midi_control_t *state);
uint16_t midi_control_assign_output(const midi_control_t *state);
/* 平滑化後の基準CVに演奏中のACCENTを合成する。基準値は変更しない。 */
uint16_t midi_control_assign_with_accent(const midi_control_t *state, accent_mode_t mode,
                                       unsigned level, bool playing, bool accent);
#endif
