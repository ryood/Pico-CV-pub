# リズムパターンを編集する

リポジトリの [`firmware/pico-cv/rhythm_patterns.txt`](../firmware/pico-cv/rhythm_patterns.txt) をVSCodeで開きます。1行が1パターンで、コロンの左が表示名、右が演奏順です。右側の文字1つが1ステップです。

| 記号 | 動作 |
| --- | --- |
| `N` | 普通の音を鳴らす（NOTE） |
| `R` | 休む（REST） |
| `T` | 直前の音を伸ばす（TIE） |
| `S` | 前の音から滑らかにつなぐ音（SLIDE付きNOTE） |
| `A` | アクセントを付ける音（ACCENT付きNOTE） |
| `X` | 滑らかにつなぎ、アクセントも付ける音（SLIDE＋ACCENT付きNOTE） |

SLIDEは、**接続先の音の位置**に `S` または `X` を書きます。たとえば `NSNN` は1番目の音から2番目の音へ滑ります。

## コピーして1ステップだけ変える

1. 標準の `PULSE: NRNR` の行をコピーし、ファイルの末尾に貼り付けます。標準の先頭24行分のパターンは、製品標準の並び順とIDを保つためそのまま残します。
2. コピーした行の名前を `MY PULSE` に変えます。
3. 右側の3文字目だけを `N` から `A` に変えます。これで3ステップ目にアクセントを付けられます。

```text
# 自分のパターン
MY PULSE: NRAR
```

名前は英大文字・数字・半角スペースで1〜8文字とし、他のパターンと重複しない名前を付けます。標準分を含めて最大255パターン、1パターンは1〜255ステップです。空行と、行頭の空白を除いて `#` から始まる行は読み飛ばします。ステップ間の半角スペースとタブは区切り用で、ステップ数に入りません。コメントは独立した行に書きます。

## 保存して実機で演奏する

1. ファイルを保存します。
2. [Firmware開発ガイド](Pico-CV-firmware-guide.md#開発環境とビルド)に従って再ビルドします。
3. 生成したUF2を[基本操作ガイド](Pico-CV-basic-operation-guide.md#bootselでfirmwareを書き込む)に従って書き込みます。
4. 実機のARPをONにし、RHYTHMから追加した名前を選んで演奏します。

ビルド時にCMakeが定義を検証して変換します。エラーが出たら、ビルド出力の `rhythm_patterns.txt` に続く行番号とメッセージを確認します。重複名、長すぎる名前・パターン、コロンの欠落、使えない記号などを修正して保存し、再ビルドします。NOTEを含まないパターンには警告が出ます。エラーでビルドが止まった場合は修正後に再ビルドします。

ACCENTの起動時設定は **ADD／25%** です。`A` と `X` のあるNOTEで、MOD（CC1）、任意CC、Velocityなどから作るAssign CVの基準値にレベル分を加え、出力上限で止まります。ARPがOFFのとき、ACCENTは通常演奏に影響しません。ACCENT MODEを `OFF` にすると基準値を使い、Assign Sourceを `OFF` にするとAssign CV出力を無効にします。Rhythm Patternを切り替えても選んだACCENT MODEは維持されます。

## ライセンス

Copyright (c) 2026 ryood (PNPN Manufactory)

本ガイドの本文には [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) を適用します。[公開技術資料のライセンス](Pico-CV-documentation-license.md)
