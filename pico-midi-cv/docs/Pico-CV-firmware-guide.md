# Pico MIDI-CV Firmware開発ガイド

対象はRaspberry Pi Pico 2 H用のPico MIDI-CV Firmwareです。以下のパスとコマンドは製品フォルダーの `pico-midi-cv/` を基準にしています。

## 開発環境とビルド

### Windows 11＋VS Code（標準手順）

1. [VS CodeのWindows版](https://code.visualstudio.com/docs/setup/windows)をダウンロードし、User Installerでインストールします。既定のインストール先は `%LOCALAPPDATA%\Programs\Microsoft VS Code` です。
2. VS Codeの **Extensions**（`Ctrl+Shift+X`）で **Raspberry Pi Pico**（公開元 Raspberry Pi、ID `raspberry-pi.raspberry-pi-pico`）を検索し、手動でインストールします。[Raspberry Pi公式拡張機能](https://github.com/raspberrypi/pico-vscode)
3. GitHubの公開リポジトリからソース一式を取得します。ZIPの場合は **Code → Download ZIP** を選び、展開します。Gitの場合は **Code → HTTPS** のURLをコピーし、Gitを使えるターミナルで `git clone <コピーしたURL>` を実行します。[ZIPで取得](https://docs.github.com/en/repositories/working-with-files/using-files/downloading-source-code-archives) · [Gitで取得](https://docs.github.com/en/repositories/creating-and-managing-repositories/cloning-a-repository)
4. VS Codeの **ファイル → フォルダーを開く** で、取得したツリー内の `pico-midi-cv/firmware/pico-cv`（`CMakeLists.txt` があるフォルダー）を開きます。共通USBコードを参照するため、隣の `firmware/usb-device` も元の位置に置きます。同梱のVS Code設定で認識されるため、通常は **Import Pico Project** も **New Project** も不要です。
5. Pico拡張機能によるSDK・ツールの自動取得とCMakeの構成が終わるまで待ちます。初回の自動取得には10分以上かかる場合があります。必要に応じてVS Codeを再起動し、準備が完了するまで待ちます。ボードは `pico2`、Pico SDKは **2.2.0**（TinyUSB 0.18.0同梱）です。Arm GNU Toolchain **14.2.Rel1**、picotool **2.2.0-a4**、CMake **3.31.5**、Ninja **1.12.1** を使います。
6. 開発環境の準備が完了したら、VS Codeの左側にある **Raspberry Pi Pico Project** アイコンをクリックし、**Compile Project** を実行します。正常終了すると、開いたフォルダーの `build/pico-cv.uf2` に生成されます。公開リポジトリのルートからの相対パスは `pico-midi-cv/firmware/pico-cv/build/pico-cv.uf2` です。
7. 生成したUF2を[基本操作ガイド](Pico-CV-basic-operation-guide.md#bootselでfirmwareを書き込む)のBOOTSEL＋RESET SW手順で実機に書き込みます。この書き込みにDebug Probeは不要です。

上記の相対パスはローカルビルドの出力先です。組み立てた本体に配布版を書き込む場合は、[基本操作ガイド](Pico-CV-basic-operation-guide.md#bootselでfirmwareを書き込む)から配布用UF2を取得できます。

### コマンドラインでビルドする場合

Pico SDK 2.2.0（TinyUSB 0.18.0を含む）、Arm GNU Toolchain 14.2.Rel1、CMake、Ninja、picotool 2.2.0-a4を用意します。SDKのサブモジュールを取得し、`PICO_SDK_PATH` にSDKのルートを設定します。ArmコンパイラとNinjaを実行できる環境で、製品フォルダーの `pico-midi-cv/` から次を実行します。

```sh
cmake -S firmware/pico-cv -B build/pico-cv -G Ninja -DPICO_BOARD=pico2 -DCMAKE_BUILD_TYPE=Release -DPICO_CV_CDC_DIAGNOSTICS=OFF
cmake --build build/pico-cv --target pico-cv
```

生成物はビルド先の `pico-cv.elf` と `pico-cv.uf2` です。実機へのUF2書き込みは[基本操作ガイド](Pico-CV-basic-operation-guide.md#bootselでfirmwareを書き込む)を参照してください。

ホストテストを行う場合は、ホスト用Cコンパイラで別のビルド先を使います。

```sh
cmake -S firmware/pico-cv/tests -B build/pico-cv-host -G Ninja
cmake --build build/pico-cv-host
ctest --test-dir build/pico-cv-host --output-on-failure
```

## 主なソース

`firmware/pico-cv` 配下のパスです。USBデバイスの共通設定だけは隣の `firmware/usb-device` にあります。

| ファイル | 役割 |
| --- | --- |
| `src/main.c`、`include/board_config.h` | メインループ、処理の接続、ピン定義 |
| `src/midi_input.c`、`src/midi_parser.c`、`src/usb_midi_packet.c` | MIDI入力の振り分け、パース、USB-MIDIパケット処理 |
| `src/note_manager.c`、`src/note_output.c`、`src/note_playback.c`、`src/pitch_cv.c` | 押鍵状態、発音、Pitch CVとGate |
| `src/arp.c`、`src/rhythm.c` | ARP、テンポ、リズムパターン |
| `src/glide.c`、`src/glide_time_control.c`、`src/glide_pot_adc.c` | Glide処理、POTからの設定値、ADC取得 |
| `src/ui_hardware.c`、`src/ui.c`、`src/ui_oled.c` | 物理操作、画面遷移、OLED表示 |
| `src/settings_*.c`、`src/preset_*.c`、`cmake/preset_flash_guard.ld` | 設定・PRESETの保存とFlash予約領域の保護 |
| `../usb-device/usb_device.cmake`、`../usb-device/usb_descriptors.c` | USB識別子、MIDI／CDCデバイスの定義 |

## リズムパターンを追加する

現行ツリーでは `firmware/pico-cv/rhythm_patterns.txt` を開き、末尾にパターンを追加して保存します。記号、命名規則、編集例は[リズム編集ガイド](rhythm-pattern-editing.md)を参照してください。CMakeがビルド時に定義を検証・変換します。VS Codeでは **Compile Project** を再実行します。コマンドラインでは上記の `pico-cv` ターゲットを再ビルドします。新しいUF2を書き込み、ARPの `RHYTHM` で追加した名前を選びます。

## AUX SW／POTを独自機能に使う

| 操作子 | 現行の割り当てと変更箇所 |
| --- | --- |
| AUX SW（GP6） | `src/ui_hardware.c` が `ui_aux_pressed()` で押下を取得し、`ui_event_t.arp_pressed` を作ります。独自動作への割り当ては、`src/main.c` の `arp_toggled` 分岐で変更します。 |
| AUX POT（GP27／ADC1） | `src/glide_pot_adc.c` がGLIDE POTと交互にサンプリングします。`src/main.c` の `POT_ADC_AUX` 分岐を変更します。現行ではARP ON時に `arp_sample_tempo()` へ渡し、ARP OFF時は未割り当てです。 |

Normalモードだけに機能を追加する場合は、AUX POTを使う側で `arp.enabled` を見て振り分けます。AUX SWの動作を変更する際は、同じ入力イベントでのPANIC優先と、画面切替時にほかの操作を適用する条件も確認してください。

## USB識別子とライセンス

USB-MIDIは実験機能です。既定のVID/PID `0xCAFE:0x400B` は開発用で、Pico-CV向けの正式割当ではありません。利用許諾のある識別子を使うビルドでは、CMakeで `PICO_CV_USB_LOCAL_TEST_IDS=OFF` とし、`PICO_CV_USB_VID` と `PICO_CV_USB_PID` を `0xNNNN` 形式で指定します。[USB識別子と頒布方針](Pico-CV-USB-distribution-policy-public.md)

Copyright (c) 2026 ryood (PNPN Manufactory)

公開対象の独自Firmwareには [MITライセンス](../LICENSE) を適用し、第三者コードは元の著作権表示と条件を維持します。実行形式を頒布する際は対応する第三者通知と原文を添付します。[第三者ライセンス通知](../THIRD_PARTY_NOTICES.md) · [ライセンス原文](../licenses/)

本ガイドの本文には [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) を適用します。[公開技術資料のライセンス](Pico-CV-documentation-license.md)
