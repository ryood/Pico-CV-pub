# Pico MIDI-CV Firmware書き込み・基本操作ガイド

対象は Pico-CV Proto-B Rev.1 と Pico-CV UI-Expander Proto-B です。基板の実装と通電前の確認は[製作ガイド](Pico-CV-assembly-guide.md)を参照してください。

## BOOTSELでFirmwareを書き込む

1. データ通信対応のUSBケーブルで本体をPCに接続します。
2. Pico 2 Hの **BOOTSEL** ボタンを押したままにします。
3. **RESET SW** を押して離します。本体のRESET SW、または接続済みのUI ExpanderのRESET SWを使えます。
4. USBドライブが表示されたら、BOOTSELを離します。
5. Pico MIDI-CVのPico 2用UF2ファイルをUSBドライブにコピーします。
6. 書き込みが完了すると、Pico 2 Hが自動で再起動します。UI Expanderを接続している場合は、OLEDに演奏画面が表示されることを確認します。

本体のRESET SW（SW1）とUI ExpanderのRESET SW（SW5）は、J7とJ1の13番ピンを通じてPico 2 Hの同じRUN端子（物理ピン30）につながっています。[本体回路図](Pico-CV-Proto-B-Rev.1-schematic-public.pdf) · [UI Expander回路図](Pico-CV-UI-Expander-Proto-B-schematic-public.pdf)

代替手順として、USBケーブルを抜き、BOOTSELを押したままPCに接続し直して手順4へ進みます。[Raspberry Pi Pico 2 データシート](https://pip-assets.raspberrypi.com/categories/1005-raspberry-pi-pico-2/documents/RP-008299-DS-1-pico-2-datasheet.pdf?disposition=inline#page=15)

Pico MIDI-CV Firmware v0.1.0 の配布ファイルは [pico-midi-cv-v0.1.0-pico2.uf2](../releases/pico-midi-cv-v0.1.0-pico2.uf2) です。対応するライセンス文書は [配布 ZIP](../releases/pico-midi-cv-v0.1.0-pico2.zip) に同梱しています。

## 接続とUSB給電

UI Expanderの接続はUSB給電を外して行います。本体J7とUI Expander J1を、ピン1同士がつながるストレート結線のIDCリボンケーブルで接続します。[部品配置図・基板間結線図](Pico-CV-Proto-B-assembly-layout-and-wiring-public.pdf)

| 本体端子 | 接続先 |
| --- | --- |
| MIDI IN（J5） | MIDI鍵盤などのMIDI OUT。3.5 mm TRS Type-Aに対応するケーブルまたは変換アダプターを使用 |
| PITCH CV（J1） | VCOなどの1 V/oct入力 |
| GATE OUT（J4） | エンベロープジェネレーターなどのGate入力 |
| ASSIGN CV（J2） | 必要に応じてモジュレーション入力 |

接続後、Pico 2 HのUSB端子から給電します。TRS MIDIでの演奏はUSB電源アダプターで給電できます。

## Normalモードで演奏する

OLEDに `ARP` または `ARP H` が表示されている場合は、AUX SWでARPをオフにします。`SETTINGS` の `MIDI INPUT` を `TRS` に設定し、`MIDI CHANNEL` を送信機のチャンネルに合わせます。受信チャンネルの既定値は1です。

| 操作子 | Normalモードでの動作 |
| --- | --- |
| GLIDE SW | 短押しで `OFF` と `LEGATO ONLY` を切り替えます。`ALWAYS` のときに押すと `OFF` になります。 |
| GLIDE POT | 音程が移る時間または速度を調整します。OLEDに `TIME` では ms、`RATE` では ms/oct で表示します。 |
| GATE SW | 演奏画面で短押しすると `LEGATO` と `RETRIGGER` が切り替わります。重ね弾きでGateを維持する場合は `LEGATO`、新しいノートでGateを立ち上げ直す場合は `RETRIGGER` を使います。 |
| BACK 長押し（約1秒） | どの画面でもPANICを実行します。演奏を止め、GateをLow、Assign CVを0にして通常画面へ戻ります。Pitch CVは最後の値を保持し、次の有効なNote Onから演奏できます。 |

## 基本設定と保存

1. 演奏画面で **ENTER** を押して `SETTINGS` を開きます。
2. **Encoder** を回して項目を選び、**ENTER** で編集します。Encoderで値を変え、ENTERで確定します。**BACK** の短押しは、編集中なら取り消し、一覧では演奏画面へ戻ります。
3. 設定を次回起動時にも使うには、演奏を止めて `SAVE SETTINGS` を選び、ENTERを押します。`SETTINGS SAVED` が表示されたら保存完了です。Glideの時間・速度は起動時のGLIDE POTの位置に従います。

| 設定 | 用途 |
| --- | --- |
| `MIDI INPUT`／`MIDI CHANNEL` | 入力元と受信チャンネルを選びます。 |
| `BEND RANGE`／`ASSIGN SOURCE` | Pitch Bendの幅とAssign CVの割り当てを選びます。 |
| `GLIDE MODE` | `OFF`、重ね弾きで効く `LEGATO ONLY`、離鍵後の次の押鍵にも効く `ALWAYS` から選びます。 |
| `GLIDE RATE MODE` | `TIME` は移動時間が一定、`RATE` は1オクターブあたりの時間が一定です。 |
| `GATE MODE`／`RETRIGGER LOW` | Gateモードと、再トリガー時のLow時間を設定します。 |

## USB-MIDI（実験機能）

PCとUSBで接続し、`MIDI INPUT` を `USB` に設定します。TRSも併用する場合は `MERGE` を選びます。PC側ではMIDI出力先に `Pico-CV` を選び、送信チャンネルを合わせます。USB-MIDIとMERGEの動作はPCやソフトウェアの組み合わせに依存します。[USB-MIDIの利用条件](Pico-CV-USB-distribution-policy-public.md)

## ライセンス

Copyright (c) 2026 ryood (PNPN Manufactory)

本ガイドの本文には [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) を適用します。[公開技術資料のライセンス](Pico-CV-documentation-license.md)
