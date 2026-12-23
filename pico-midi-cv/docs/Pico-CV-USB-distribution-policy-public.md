# Pico MIDI-CVのUSB-MIDIについて

Pico MIDI-CVは、PCなしで使えるTRS MIDI-CVコンバーターです。対象基板は Pico-CV Proto-B Rev.1 と Pico-CV UI-Expander Proto-B です。USB給電とBOOTSELによるFirmware更新も利用できます。

PCとのUSB-MIDI接続、USBを含むMIDI Merge、USB MIDI Clock同期は実験機能です。動作や同期精度はOS、DAW、機器の組み合わせ、Clockとトランスポートの送信設定に依存します。認識や同期が安定しないときは、TRS MIDI入力を利用できます。

USBデバイス名は `Pico-CV` です。既定のVID/PID `0xCAFE:0x400B` は開発用で、Pico-CV向けに正式割当された番号ではありません。公衆への頒布に対する使用許諾は確認していません。USB-IFの製品認証は取得していません。同じ番号を使う別の機器とは識別情報が競合する場合があります。利用許諾のある識別子への変更方法は[Firmware開発ガイド](Pico-CV-firmware-guide.md#usb識別子とライセンス)を参照してください。

Firmwareは公開ソースのライセンスに従って改変・再ビルドできます。改変に起因する不具合は改変者が調査し、必要に応じて公式Firmwareに戻して動作を確認してください。法令に基づく購入者の権利と販売者の責任は引き続き適用されます。
