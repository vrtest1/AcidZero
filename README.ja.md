# AcidZero（ドラム・リード・和音・ソング機能を足したフォーク）

M5Stack Cardputer Zero 用のアシッドベース・シンセ [kurogedelic/AcidZero](https://github.com/kurogedelic/AcidZero) を元にした改造版です。
すばらしい元アプリを作ってくださった Leo Kuroshita さんに感謝します。

| | |
| --- | --- |
| ![ベース](docs/fork-303.png) | ![ドラム](docs/fork-drums.png) |
| ![リード1](docs/fork-lead.png) | ![リード2（和音）](docs/fork-lead2.png) |
| ![パターン](docs/fork-patterns.png) | ![ソング](docs/fork-song.png) |
| ![ファイル](docs/fork-files.png) | |

## 足した機能

- **ドラム**: 909 風の8音 × 16ステップ。アクセントと、出来合いのビート4種つき
- **リード2本**: ストリングスやピアノなど13音色から別々に選べる。音を伸ばす、ビブラート、テンポに合うエコー
- **和音**: リード2は、キー1つで3和音（メジャー、マイナー、7th、マイナー7、sus4、dim、パワーコード）
- **パターン8個（A〜H）**: 再生中に押すと、次の小節の頭から切り替わる
- **ソング**: パターンを最大32個並べて再生
- **ファイル**: 名前を付けて保存・読み込み。作業中のものも自動保存
- **ヘッドホン用の音**: 挿すと自動で切り替わる（深いキック、ステレオ）
- **キー**: 音符を鍵盤の形に。sym なしでテンポとオクターブ、fn+S / fn+D でシステム音量

全部鳴らしても、CPU は1コアの約16%です。

## 入れ方

[Releases](https://github.com/vrtest1/AcidZero/releases) から `.deb` をダウンロードして Cardputer Zero に送り、次を実行します。

```sh
sudo dpkg -i acidzero_*_arm64.deb
```

本体を再起動すると、ランチャーに「AcidZero」が出ます。元の AcidZero が入っている場合は置き換わります。消すときは `sudo dpkg -r acidzero` です。
Cardputer Zero Lite（Debian 13 trixie）で動かしています。

## 操作

**Tab** でベース → ドラム → リード1 → リード2 と切り替え、**Space** で再生・停止、**Esc 長押し**で終了、**fn+S / fn+D** で音量、**fn+F / fn+X** でテンポです。

### ベースとリード

| キー | 動き |
| --- | --- |
| `A`〜`L` と `W E T Y U O P` | 音符（鍵盤の形、`A` = ド） |
| `Z` / `C` | 前 / 次のステップ |
| `Enter` | 音を入れるたびに次へ進む（ADV） |
| `N` / `M` | オクターブ下 / 上 |
| `V`、`X` | 休符、アクセント |
| `B` | ベースはスライド、リードは前の音を伸ばす |
| `1`〜`0` | 5つのノブ（2つで1組） |
| `Q` | ベースは波形、リードは次の音色（`Backspace` で前） |
| `R` | パターン画面 |
| `I` | ベースとリード1は設定（MIDI、出力）、リード2は和音の種類（そのステップと、次に入れる音） |

### ドラム

| キー | 動き |
| --- | --- |
| `1`〜`8` | 音を選ぶ（BD SD CP CH OH LT HT CY） |
| `Q`〜`I`、`A`〜`K` | 16ステップ（なし → 普通 → アクセント） |
| `X` | 出来合いのビート |
| `9` / `0` | 音量 |
| `Backspace`、`Z` | その音を消す、元に戻す |
| `B` / `N` / `M` / `L` / `O` | この音 / ベース / ドラム / リード1 / リード2 のミュート |
| `P` | パターン画面 |

### パターンとソング

| キー | 動き |
| --- | --- |
| `A`〜`H` | LIVE では次の小節から切り替え、SONG では並びに追加 |
| `Tab` | LIVE / SONG |
| `X` / `V` | LIVE でパターンのコピー / 貼り付け |
| `Backspace`、`Z` | LIVE でパターンの消去、消去・貼り付けの取り消し |
| `Z` / `X`、`Backspace` | SONG で移動、削除 |
| `J` / `K` | SONG で編集するパターンを選ぶ |
| `Enter` | 編集 |
| `N` / `M` / `L` / `O` | ベース / ドラム / リード1 / リード2 のミュート |
| `S` | ファイル |
| `R` | 戻る |

曲は `~/.config/acidzero/songs` に保存されます。

## ライセンス

MIT です（[LICENSE](LICENSE)、[NOTICE](NOTICE)）。元の AcidZero は Leo Kuroshita さん（[@kurogedelic](https://github.com/kurogedelic)）、ベースの音源 Open303 は Robin Schmidt さんの作品です。
