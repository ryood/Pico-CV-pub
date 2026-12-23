# Pico MIDI-CV 応用操作ガイド

接続、Normalモード、起動時の設定保存は[基本操作ガイド](Pico-CV-basic-operation-guide.md)を参照してください。

## ARPの操作

| 操作子 | 動作 |
| --- | --- |
| AUX SW | ARPをON／OFFします。ONにするとOLEDに `ARP` が表示されます。内部クロックでは鍵を押すと演奏を始めます。 |
| GATE SW | HOLDを切り替えます。OLEDに `ARP H` が表示されている間は、鍵を離しても保持した音で演奏を続けます。 |
| AUX POT | 内部テンポを40〜240 BPMで調整します。外部同期中も内部テンポの設定値を調整できます。 |
| GLIDE SW／GLIDE POT | 通常のARPステップのGlideをON／OFFし、POTで時間または速度を調整します。 |
| Encoder | 項目を選びます。ページ末尾から次の項目へ進むと表示ページが切り替わります。 |
| ENTER／BACK | ENTERで選択項目の編集を開始し、Encoderで値を変えます。演奏系の変更は試奏に反映され、ENTERで確定、BACK短押しで編集前の値に戻ります。`CLOCK` はENTERで適用します。編集中でなければBACK短押しで基本演奏画面に戻ります。 |

### 演奏ページとパラメータ

| ページ | 操作 |
| --- | --- |
| 基本演奏画面 | BPMまたは外部同期状態、Glide、現在の `1FINGER` を確認します。 |
| `1FINGER`、`ORDER`、`STEP` | 音の作り方、演奏順、ステップの長さを選びます。 |
| `OCTAVE`、`RHYTHM`、`GATE LEN` | オクターブ範囲、リズムパターン、ステップ内のGateの長さを設定します。 |
| コード設定 | `CHORD` ではコード種類を選び、`DIATONIC` では `KEY`、`SCALE`、`CHORD NOTES` を設定します。`NONE` ではこのページを省略します。 |
| `ACCENT MODE`、`ACCENT LEVEL` | Assign CVのアクセント方式と強さを設定します。 |
| `CLOCK`、`SETTINGS` | クロック源を切り替えるか、設定一覧を開きます。 |

| 項目 | 動作 |
| --- | --- |
| `1FINGER` | `NONE` は押さえた音を使います。`CHORD` は選んだ種類のコード、`DIATONIC` はキーとスケールに沿ったコードを押鍵から作ります。 |
| `RHYTHM` | 音、休符、タイ、SLIDE、ACCENTの並びを選びます。独自パターンの追加は[リズム編集ガイド](rhythm-pattern-editing.md)を参照してください。 |
| SLIDE | パターンで指定された接続先の音へ、Gateをつないだまま音程を移します。通常ステップのGlideをオフにしても、SLIDE固有の動作は有効です。 |
| ACCENT | `ADD` はアクセント音のAssign CVに設定量を加算します。`SCALED` は基準値の範囲を縮め、通常音との差を一定にします。`OFF` はアクセントを無効にします。Assign Sourceが `OFF` の場合はAssign CVを出力しません。 |

## 外部MIDI Clockに同期する

1. MIDI送信機でMIDI Clockとトランスポートの送信を有効にします。Pico MIDI-CVの `MIDI INPUT` を使う入力に合わせます。
2. ARPをONにし、`CLOCK` で `EXT` を選んでENTERを押します。
3. 送信機からMIDI Startを送り、鍵を押します。24 PPQNのClockに同期し、OLEDに推定BPMと状態が表示されます。Stopで停止し、Startで先頭、Continueで有効な停止位置から再開します。

Clockだけでは開始されません。同期が途絶えて送信側と位相を揃え直す場合は、新しいStartを送ります。`MERGE` では最初に受理したStartの入力元が同期の基準になります。内部テンポに戻すには `CLOCK` を `INT` にします。USB経由の同期は実験機能です。

## PRESETを保存・呼び出す

1. 鍵を離し、`SETTINGS` の `SAVE PRESET` または `LOAD PRESET` を開きます。ARPがONの場合は、演奏ページの `SETTINGS` から入ります。
2. Encoderで `PRESET 1`〜`PRESET 8` を選びます。`SAVED` は保存済み、`EMPTY` は空きです。
3. ENTERで実行し、BACKで取り消します。保存時に `OVERWRITE?` が出たら、ENTERで上書き、BACKでスロット選択に戻ります。

HOLDで保持した音だけが鳴っている場合は、有効な保存・呼び出しの最終確定時にHOLDを解除します。空きスロットやリズム名の不一致で呼び出せない場合は、HOLDと演奏設定を維持します。PRESETはARPの演奏設定、Glide／Gate、Assign CVなどを保存します。MIDI入力・受信チャンネル、ARPのON／OFF、クロック源は呼び出し前の設定を維持します。BPMとGlideの数値は現在のPOT位置に従います。基本設定の起動時保存には `SAVE SETTINGS` を使います。

## ライセンス

Copyright (c) 2026 ryood (PNPN Manufactory)

本文には [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) を適用します。[公開技術資料のライセンス](Pico-CV-documentation-license.md)
