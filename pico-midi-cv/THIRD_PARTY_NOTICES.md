# Pico MIDI-CV 第三者ソフトウェア通知

対象は Pico MIDI-CV Firmware v0.1.0 です。著作権表示、ライセンス条件、免責事項の原文は、同梱の `licenses/` に収録しています。

## Firmwareに組み込まれるソフトウェア

| ソフトウェア・出典 | 著作権者・ライセンス | 同梱文書 |
| --- | --- | --- |
| [Raspberry Pi Pico SDK 2.2.0](https://github.com/raspberrypi/pico-sdk/tree/2.2.0) | Raspberry Pi (Trading) Ltd. ほか。BSD-3-Clause | [ライセンス原文](licenses/pico-sdk-2.2.0.txt) |
| [pico_printf](https://github.com/raspberrypi/pico-sdk/tree/2.2.0/src/rp2_common/pico_printf)（Pico SDK 2.2.0 同梱） | © 2014–2019 Marco Paland、PALANDesign。MIT | [ライセンス原文](licenses/pico-sdk-2.2.0-printf.txt) |
| [TinyUSB 0.18.0](https://github.com/hathach/tinyusb/tree/0.18.0) の USB Device Stack と、`dynamic_configuration` サンプルに由来する USB ディスクリプタ | Ha Thach (tinyusb.org)、Raspberry Pi (Trading) Ltd. ほか。MIT。サンプルは © 2019 Ha Thach (tinyusb.org) | [ライブラリ原文](licenses/tinyusb-0.18.0.txt) · [ファイル別表示](licenses/tinyusb-0.18.0-linked-headers.txt) · [サンプル原文](licenses/tinyusb-0.18.0-dynamic-configuration.txt) |
| [Arm GNU Toolchain 14.2.Rel1](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) の GCC 14.2.1 ランタイムおよび起動コード | Free Software Foundation, Inc.。GPL-3.0-or-later WITH GCC-exception-3.1 | [GPL v3](licenses/arm-gnu-14.2.rel1-gcc-COPYING3.txt) · [GCC Runtime Library Exception 3.1](licenses/arm-gnu-14.2.rel1-gcc-COPYING.RUNTIME.txt) · [ファイル別表示](licenses/arm-gnu-14.2.rel1-gcc-linked-headers.txt) |
| [Arm GNU Toolchain 14.2.Rel1](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) 同梱の newlib 4.4.0 | Red Hat、Arm Ltd. ほか。適用条件はファイルごとの通知を参照 | [COPYING.NEWLIB](licenses/arm-gnu-14.2.rel1-newlib-COPYING.NEWLIB.txt) · [ファイル別表示](licenses/arm-gnu-14.2.rel1-newlib-linked-headers.txt) |

## ソースコードに含まれるスクリプト

Pico SDKインポートスクリプトには、
[Pico SDKのBSD-3-Clauseライセンス](licenses/pico-sdk-2.2.0.txt)
が適用されます。

## ビルドツール

ビルドツール本体は配布物に含まれません。
使用する開発環境についてはFirmware開発ガイドを参照してください。
