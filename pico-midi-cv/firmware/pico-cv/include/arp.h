/* 通常演奏と共通出力を切り替える内部クロックアルペジエータ。 */
#ifndef ARP_H
#define ARP_H
#include "midi_input.h"
#include "midi_parser.h"

#include "note_output.h"
#include "note_manager.h"
#include "rhythm.h"
#include <stddef.h>

#define ARP_MAX_OCTAVES 4u
#define ARP_MIN_BPM 40u
#define ARP_MAX_BPM 240u
#define ARP_DEFAULT_BPM 120u
#define ARP_GATE_LENGTH_STEP 5u
#define ARP_GATE_LENGTH_MAX 100u
#define ARP_GATE_LENGTH_DEFAULT 50u

typedef enum {
    ARP_PATTERN_UP,
    ARP_PATTERN_DOWN,
    ARP_PATTERN_UP_DOWN,
    ARP_PATTERN_UP_DOWN_2,
    ARP_PATTERN_RANDOM,
    ARP_PATTERN_AS_PLAYED,
    ARP_PATTERN_COUNT
} arp_pattern_t;

typedef enum {
    ARP_RATE_QUARTER,
    ARP_RATE_EIGHTH,
    ARP_RATE_EIGHTH_TRIPLET,
    ARP_RATE_SIXTEENTH,
    ARP_RATE_SIXTEENTH_TRIPLET,
    ARP_RATE_THIRTY_SECOND,
    ARP_RATE_COUNT
} arp_rate_t;

typedef enum { ARP_MODE_NORMAL, ARP_MODE_CHORD, ARP_MODE_DIATONIC, ARP_MODE_COUNT } arp_mode_t;
typedef enum { ARP_CLOCK_INTERNAL, ARP_CLOCK_EXTERNAL } arp_clock_source_t;
typedef enum {
    ARP_EXT_WAIT_CLOCK,
    ARP_EXT_WAIT_START,
    ARP_EXT_RUNNING,
    ARP_EXT_STOPPED,
    ARP_EXT_LOST
} arp_external_status_t;

typedef struct {
    rhythm_step_t kind;
    uint8_t note;
    uint8_t attributes;
    uint8_t length;
    bool link_next;
    uint8_t origin_note;
    midi_input_source_t origin;
} arp_step_t;

typedef struct {
    arp_external_status_t transport;
    bool master_valid, master_lost;
    midi_input_source_t master;
    bool phrase_started;
    bool seen_clock;
    bool candidate_valid;
    bool skipped_boundary;
    uint8_t clocks_until_step;
    uint32_t interval_us;
    uint32_t sample_clocks;
    uint64_t sample_us;
    uint64_t last_clock_us;
    uint64_t ticks;
    uint64_t gate_end_tick;
    uint64_t nominal_gate_off_us;
    uint64_t boundary_us;
    uint64_t boundary_tick;
    uint32_t step_interval_us;
    uint8_t step_clocks;
    arp_step_t candidate;
} arp_external_clock_t;

typedef enum {
    ARP_CHORD_MAJOR, ARP_CHORD_MINOR, ARP_CHORD_DIM, ARP_CHORD_AUG,
    ARP_CHORD_SUS2, ARP_CHORD_SUS4, ARP_CHORD_7TH, ARP_CHORD_MAJ7,
    ARP_CHORD_MIN7, ARP_CHORD_MAJ6, ARP_CHORD_MIN6, ARP_CHORD_POWER,
    ARP_CHORD_COUNT
} arp_chord_t;

#define ARP_KEY_COUNT 12u
typedef enum { ARP_SCALE_MAJOR, ARP_SCALE_NATURAL_MINOR, ARP_SCALE_COUNT } arp_scale_t;
typedef enum { ARP_VOICING_TRIAD, ARP_VOICING_SEVENTH, ARP_VOICING_COUNT } arp_voicing_t;
typedef enum { ARP_OOS_IGNORE, ARP_OOS_DOWN, ARP_OOS_UP, ARP_OOS_COUNT } arp_oos_t;

typedef struct {
    uint8_t key;
    arp_scale_t scale;
    arp_voicing_t voicing;
    arp_oos_t outside;
} arp_diatonic_t;

typedef struct {
    bool enabled;
    bool running;
    arp_clock_source_t clock_source;
    arp_external_clock_t external;
    bool hold;
    uint8_t held_notes[MIDI_NOTE_COUNT];
    size_t held_count;
    note_press_list_t held_presses;
    uint8_t voice_note;
    midi_input_source_t voice_origin;
    uint16_t bpm;
    uint8_t last_note;
    bool descending;
    bool pattern_restart;
    arp_pattern_t pattern;
    arp_rate_t rate;
    uint8_t octaves;
    uint8_t gate_length;
    bool full_gate;
    rhythm_id_t rhythm;
    uint8_t rhythm_position;
    bool note_started;
    bool slide_link;
    bool accent;
    arp_mode_t mode;
    arp_chord_t chord;
    uint8_t chord_root;
    arp_diatonic_t diatonic;
    bool reevaluate;
    uint8_t previous_tones[4];
    size_t previous_tone_count;
    uint16_t clock_divisor;
    uint16_t clock_remainder;
    uint32_t random_state;
    uint64_t step_us;
    uint64_t gate_off_us;
} arp_t;

/* 起動時はOFF。BPMはAUX POTの初回取得まで120。 */
void arp_init(arp_t *arp);
/* 変更したテンポは次のステップから使用する。 */
void arp_set_bpm(arp_t *arp, unsigned bpm);
/* 次の発音から適用し、既存の発音時刻・Gate期限・選音順を保持する。 */
void arp_set_rate(arp_t *arp, arp_rate_t rate);
/* 次のNOTEからGate Lengthを適用する。発音済みの期限は保持する。 */
void arp_set_gate_length(arp_t *arp, unsigned percent);
/* クロック源の切替では押鍵と旧出力を解除する。 */
note_output_action_t arp_set_clock_source(arp_t *arp, note_output_t *output,
    arp_clock_source_t source, uint16_t bend);
/* 発音を止めて位相とフレーズを初期化し、次のClockを位置0とする。 */
note_output_action_t arp_start_external(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us);
/* 有効な停止位置があるときだけ、次のClockから進行を再開する。 */
void arp_continue_external(arp_t *arp, uint64_t now_us);
/* 受信順に境界を評価し、最新の候補をarp_pollまで保持する。 */
note_output_action_t arp_receive_clock(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us);
/* 出力だけを止め、押鍵・HOLD・停止位置を保持する。 */
note_output_action_t arp_stop_external(arp_t *arp, note_output_t *output, uint16_t bend);
/* 外部クロックの表示用状態を返す。 */
arp_external_status_t arp_external_status(const arp_t *arp);
/* 推定が有効なら表示用の整数BPMを返す。 */
/* MERGE時のみ、Startによるマスター選択と同期メッセージの入力元を判定する。 */
bool arp_route_realtime(arp_t *arp, midi_input_source_t origin,
                        midi_event_type_t type, uint64_t now_us);
/* マスター喪失では再開位置を破棄し、他ポートの押鍵とHOLDを保持する。 */
note_output_action_t arp_external_port_lost(arp_t *arp, note_output_t *output,
    midi_input_source_t origin, uint16_t bend);
bool arp_external_bpm(const arp_t *arp, unsigned *bpm);
/* 有効なPatternへの変更を次の発音ステップから適用する。 */
void arp_set_pattern(arp_t *arp, arp_pattern_t pattern);
/* 次のNOTEから展開数を変更する。選音位置・期限は維持する。 */
void arp_set_octaves(arp_t *arp, unsigned octaves);
/* 次のリズムステップから先頭を適用する。選音と期限は保持する。 */
void arp_set_rhythm(arp_t *arp, rhythm_id_t rhythm);
/* 選音のみ次の発音から変更する。押鍵と期限は保持する。 */
void arp_set_mode(arp_t *arp, arp_mode_t mode);
void arp_set_chord(arp_t *arp, arp_chord_t chord);
/* 調の設定を更新し、次のポーリングで保持中の鍵を再評価する。 */
void arp_set_diatonic(arp_t *arp, arp_diatonic_t settings);
/* ARP ON/OFFの切替では旧出力と押鍵を解除する。次のNote Onで演奏を始める。 */
note_output_action_t arp_set_enabled(arp_t *arp, note_output_t *output,
    bool enabled, uint16_t bend);
/* HOLD ONで押鍵を取り込み、OFFで物理押鍵へ戻す。押鍵がなければ停止する。 */
note_output_action_t arp_set_hold(arp_t *arp, note_output_t *output,
    bool enabled, uint16_t bend);
/* 外部停止時にARPの予約とHOLDを解除する。 */
void arp_cancel(arp_t *arp);
/* 入力元の物理押鍵とHOLDを解除し、失効した発音を停止する。 */
note_output_action_t arp_release_source(arp_t *arp, note_output_t *output,
    midi_input_source_t origin, uint16_t bend);
/* ARP ON中の物理Note On/Offを処理する。 */
note_output_action_t arp_note_on(arp_t *arp, note_output_t *output,
    uint8_t note, uint64_t now_us);
note_output_action_t arp_note_on_from(midi_input_source_t origin, arp_t *arp, note_output_t *output,
    uint8_t note, uint64_t now_us);
note_output_action_t arp_note_off(arp_t *arp, note_output_t *output,
    uint8_t note, uint16_t bend);
note_output_action_t arp_note_off_from(midi_input_source_t origin, arp_t *arp, note_output_t *output,
    uint8_t note, uint16_t bend);
/* 出力の確定を保護する前に、処理すべき期限の有無を調べる。 */
bool arp_due(const arp_t *arp, const note_output_t *output, uint64_t now_us);
/* 期限に達したGateまたはステップを1件処理する。 */
note_output_action_t arp_poll(arp_t *arp, note_output_t *output,
    uint16_t bend, uint64_t now_us);
/* 共通出力に加えて、次のARPステップの予約も保存を抑止する。 */
bool arp_storage_stopped(const arp_t *arp, const note_output_t *output);
/* AUX POTを平滑化し、丸め境界の小さな揺れを抑える。 */
void arp_sample_tempo(arp_t *arp, int32_t *filtered_q8, uint16_t raw);

#endif
