/* 時間一定の形状と速度一定の直線Glideと、Bend込みの最終DAC出力を管理する。 */
#ifndef GLIDE_H
#define GLIDE_H

#include <stdbool.h>
#include <stdint.h>
#include "pitch_cv.h"

#define GLIDE_OFF 0u
#define GLIDE_ALWAYS 1u
#define GLIDE_LEGATO_ONLY 2u
#define GLIDE_TIME_CONSTANT 0u
#define GLIDE_RATE_CONSTANT 1u
#define GLIDE_CURVE_LINEAR 0u
#define GLIDE_CURVE_FAST_START 1u
#define GLIDE_CURVE_SLOW_START 2u
#define GLIDE_MAX_MS 5000u
#define GLIDE_UPDATE_US 1000u

typedef struct {
    pitch_cv_config_t config;
    bool has_note; /* 有効ノートを一度でも選択したPitch基準の有無。 */
    uint8_t last_note; /* 停止基準とは別に最後の選択ノートを保持。 */
    bool active; /* 選択音の再生中。補間完了後も停止まで有効。 */
    bool moving; /* 目標音程への補間中。 */
    uint32_t curve;
    float start_voltage;
    float target_voltage;
    float stopped_voltage; /* 全解除時に一度だけ固定するBendなし基準。 */
    uint64_t start_us;
    uint64_t duration_us;
    uint64_t next_update_us;
    uint16_t last_code;
} glide_t;

typedef struct {
    bool changed;
    uint16_t code;
} glide_output_t;

/* 起動時DAC code 0に合わせる。返したchanged出力は呼出側が直ちに送る。
 * last_codeはこの契約により最後にDACへ反映した値を表す。
 */
void glide_init(glide_t *state, const pitch_cv_config_t *config);

/* 音程切替時だけ呼ぶ。overlapは入力前に押下ノートがあったかを示す。
 * 初回ノート・OFF・0msは即時。他のmodeはOFF、時間は5000msへ制限。
 * rate_mode=1はtime_msをms/Vとして距離から所要時間を求める。
 * その他は時間一定。距離比例の所要時間は5000msに制限しない。
 * curve=0は直線、1は最初が速い、2は最初が遅い。範囲外は直線。
 * 速度一定ではcurveを無視して直線にする。
 * 開始点は最後のDAC codeから現在Bendを除いて求める。
 * 設定はこの呼出時のみ取り込み、Bendによって再開始しない。
 */
glide_output_t glide_select(glide_t *state, uint8_t note, bool overlap,
                            uint32_t mode, uint32_t time_ms, uint32_t rate_mode,
                            uint32_t curve, uint16_t bend, uint64_t now_us);

/* 現在時刻を補間する。通常は1msごと、forceはBend受信やGate High直前用。
 * 遅れた更新を埋め合わせず現在へ追従する。到着時は目標を直接使う。
 * 停止後はforce時のみ停止基準へBendを加算。Pitch基準なしでは更新しない。
 */
glide_output_t glide_update(glide_t *state, uint16_t bend, uint64_t now_us,
                            bool force);

/* 補間中なら、現在のBendを保って目標音程へ即時に移行する。 */
glide_output_t glide_finish(glide_t *state, uint16_t bend);

/* 全解除時、未送信位置へ進めず最後のDAC電圧-Bendを停止基準にする。
 * 停止済み・Pitch基準なしでは何も変更しない。最後の選択ノートは保持。 */
void glide_stop(glide_t *state, uint16_t bend);

#endif
