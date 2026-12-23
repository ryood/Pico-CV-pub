/* 押鍵管理をリンクせず、GateとGlideを含む再生・停止を確認する。 */
#include <assert.h>
#include "note_output.h"

int main(void)
{
    note_output_t output;
    const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};
    note_output_init(&output, &config);
    assert(!note_output_is_playing(&output));

    note_output_action_t action = note_output_select(&output, 60, true, false, 0, 0);
    assert(action.pitch_changed && action.note == 60 && action.gate_changed && action.gate_high);

    assert(note_output_select_pitch(&output, action.note, false, GLIDE_ALWAYS, 10,
        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 0).code == 2000);

    action = note_output_select(&output, 72, true, true, 5000, 1000);
    assert(action.pitch_changed && action.note == 72 && action.gate_changed && !action.gate_high);
    assert(output.pending && output.deadline_us == 6000);
    assert(!note_output_select_pitch(&output, action.note, true, GLIDE_ALWAYS, 10,
        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 1000).changed);
    assert(note_output_is_playing(&output) && !output.gate_high);
    assert(note_output_update_pitch(&output, 8192, 2000, false).code == 2100);
    assert(note_output_update_pitch(&output, 16383, 2000, true).code == 2267);
    assert(note_output_update_pitch(&output, 8192, 3000, false).code == 2200);

    action = note_output_select(&output, 67, true, false, 0, 3000);
    assert(action.pitch_changed && action.note == 67 && !action.gate_changed);
    assert(output.pending && output.deadline_us == 6000);
    assert(!note_output_select_pitch(&output, action.note, true, GLIDE_ALWAYS, 10,
        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 3000).changed);
    assert(!note_output_poll(&output, 5999).gate_changed);
    action = note_output_poll(&output, 6000);
    assert(action.gate_changed && action.gate_high);

    assert(note_output_update_pitch(&output, 8192, 6000, true).changed);
    const uint16_t target = note_output_update_pitch(&output, 8192, 13000, false).code;
    assert(target == 2583 && note_output_is_playing(&output) && !output.glide.moving);

    action = note_output_select(&output, 67, false, true, 5000, 14000);
    assert(!action.pitch_changed && action.gate_changed && !action.gate_high);
    action = note_output_stop(&output, 8192);
    assert(!action.pitch_changed && !action.gate_changed && !output.pending);
    assert(!note_output_is_playing(&output));
    assert(!note_output_poll(&output, 19000).gate_changed);
    assert(!note_output_update_pitch(&output, 8192, 19000, false).changed);
    assert(note_output_update_pitch(&output, 8192, 19000, true).code == target);
    assert(note_output_update_pitch(&output, 16383, 19001, true).code == 2750);

    action = note_output_select(&output, 64, true, false, 0, 20000);
    assert(action.pitch_changed && action.gate_changed && action.gate_high);
    assert(note_output_select_pitch(&output, action.note, false, GLIDE_OFF, 0,
        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 20000).code == 2333);
    assert(note_output_is_playing(&output));
    action = note_output_stop(&output, 8192);
    assert(!action.pitch_changed && action.gate_changed && !action.gate_high);
    return 0;
}
