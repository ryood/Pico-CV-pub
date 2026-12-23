# Pico MIDI-CV 製作ガイド

電子工作の経験者向けです。対象は Pico-CV Proto-B Rev.1 と Pico-CV UI-Expander Proto-B です。

## 部品表（BOM）

本体とUI Expanderを各1枚製作するための部品表です。[ODS](../bom/Pico-CV-Proto-B-BOM-public.ods) · [印刷用PDF](../bom/Pico-CV-Proto-B-BOM-public.pdf)

## 回路図

- [Pico-CV Proto-B Rev.1 回路図PDF](Pico-CV-Proto-B-Rev.1-schematic-public.pdf)
- [Pico-CV UI-Expander Proto-B 回路図PDF](Pico-CV-UI-Expander-Proto-B-schematic-public.pdf)

## 部品配置図・基板間結線図

- [本体・UI Expanderの部品配置図と基板間結線図（PDF）](Pico-CV-Proto-B-assembly-layout-and-wiring-public.pdf)

## 標準製作で実装しない部品

| 基板 | 参照番号 | 実装 |
| --- | --- | --- |
| Pico-CV Proto-B Rev.1 | R6、R7、R8 | 空きのままにする |
| Pico-CV UI-Expander Proto-B | R3、R4、R5 | 空きのままにする |

本体 JP1・JP2 の銅箔ジャンパーは標準製作では出荷時の状態を維持します。

## 本体基板

部品配置図を参照し、Pico 2 HのUSB端子の向き、ICの1番ピン、D1のカソード、C6の極性を合わせます。

![Pico-CV Proto-B Rev.1の部品面](images/pico-midi-cv-main-board-top.mp.jpg)

## UI Expander

D1のカソードを基板の `K` 表示に合わせます。OLED用のJ2には4ピンのメスソケットを実装します。はんだ付け前にOLEDを仮装着し、向きとピン配列を確認します。

![Pico-CV UI-Expander Proto-Bの部品面](images/pico-midi-cv-ui-expander-top.jpg)

## 基板間接続と通電前の確認

USB給電を外し、本体J7とUI Expander J1をストレート結線のIDCリボンケーブルで接続します。両端のピン1を基板側のピン1に合わせます。

![本体とUI ExpanderをIDCリボンケーブルで接続した状態](images/pico-midi-cv-boards-connected.jpg)

積層する場合は本体を下、UI Expanderを上にし、スペーサーで固定します。部品やケーブルが基板間で圧迫されていないことを確認します。通電前に極性とコネクタの向きを見直し、電源とGND間に短絡がないことを確認します。

![スペーサーで2段に組み立てた状態](images/pico-midi-cv-stacked-assembly.jpg)

## ライセンス

Copyright (c) 2026 ryood (PNPN Manufactory)

本ガイドの本文には [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) を適用します。掲載写真4点は適用対象外で、権利を留保します。[公開技術資料のライセンス](Pico-CV-documentation-license.md)
