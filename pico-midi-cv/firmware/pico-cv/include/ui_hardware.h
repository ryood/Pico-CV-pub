/* Proto-AのUI GPIOとI2C1 OLEDの薄いHardware層。 */
#ifndef UI_HARDWARE_H
#define UI_HARDWARE_H
#include "ui_oled.h"
/* UIのGPIOとOLEDを初期化する。 */
void ui_hardware_init(ui_input_t *input, ui_oled_t *oled);
ui_event_t ui_hardware_input(ui_input_t *input, uint64_t now_us);
/* タイムアウト付きで1回分だけOLED転送する。 */
void ui_hardware_display(ui_oled_t *oled, uint64_t now_us);
#endif
