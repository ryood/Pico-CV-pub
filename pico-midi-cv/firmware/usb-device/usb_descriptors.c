/* 本体と単体試験で共用する固定CDC＋MIDIディスクリプタ。 */

/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */
/* TinyUSB 0.18.0 (86ad6e56c1700e85f1c5678607a762cfe3aa2f47),
 * examples/device/dynamic_configuration/src/usb_descriptors.c を参照。 */
#include <stddef.h>

#include "pico/unique_id.h"
#include "tusb.h"

static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = PICO_CV_USB_VID,
    .idProduct = PICO_CV_USB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

enum { CDC_CONTROL, CDC_DATA, MIDI_CONTROL, MIDI_STREAMING, INTERFACE_COUNT };

static const uint8_t configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0,
                          TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_MIDI_DESC_LEN,
                          0, 100),
    TUD_CDC_DESCRIPTOR(CDC_CONTROL, 0, 0x81, 8, 0x02, 0x82, 64),
    TUD_MIDI_DESCRIPTOR(MIDI_CONTROL, 0, 0x03, 0x83, 64),
};

const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&device;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    return index == 0 ? configuration : NULL;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    static uint16_t descriptor[32];
    static const char *const strings[] = {NULL, "Pico-CV Development", PICO_CV_USB_PRODUCT_NAME};
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    (void)langid;

    if (index == 0) {
        descriptor[0] = (TUSB_DESC_STRING << 8) | 4;
        descriptor[1] = 0x0409;
        return descriptor;
    }

    const char *value;
    if (index == device.iSerialNumber) {
        pico_get_unique_board_id_string(serial, sizeof(serial));
        value = serial;
    } else if (index < sizeof(strings) / sizeof(strings[0])) {
        value = strings[index];
    } else {
        return NULL;
    }

    size_t count = 0;
    while (count < sizeof(descriptor) / sizeof(descriptor[0]) - 1 && value[count] != '\0') {
        descriptor[count + 1] = (uint8_t)value[count];
        ++count;
    }
    descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * (count + 1)));
    return descriptor;
}
