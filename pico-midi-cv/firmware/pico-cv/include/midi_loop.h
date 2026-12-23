/* 停止要求と演奏出力のループ内優先順位。 */
#ifndef MIDI_LOOP_H
#define MIDI_LOOP_H

typedef struct {
    void (*confirm_input)(void *context);
    void (*service_stop)(void *context);
    void (*receive)(void *context);
    void (*gate_deadline)(void *context);
    void (*glide_tick)(void *context);
} midi_loop_ops_t;

/* USBタスクの後、OLED転送・Flash保存の前に実行する。
 * 各出力は停止通知との競合を出力確定時にも確認する。 */
static inline void midi_loop_run(const midi_loop_ops_t *ops, void *context)
{
    ops->confirm_input(context);
    ops->service_stop(context);
    ops->receive(context);
    ops->service_stop(context);
    ops->gate_deadline(context);
    ops->service_stop(context);
    ops->glide_tick(context);
    ops->service_stop(context);
}
#endif
