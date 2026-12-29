# hajimu_camera

Camera capture and recording for Hajimu · [v0.3.0](https://github.com/ReoShiozawa/hajimu_camera/releases/tag/v0.3.0) · [API](#api) · [技術資料](docs/usage.md) · [変更履歴](CHANGELOG.md)

FFmpegで静止画の保存、連続フレーム取得、時間指定のMP4録画ができます。テスト映像ならカメラ権限も実機も不要です。
Timed MP4 recording is available in this source build. See [録画 / Recording](docs/usage.md).

## 導入

[はじむ](https://github.com/ReoShiozawa/hajimu) v1.5.2 と最新の署名付き公式レジストリで確認しています。対象は macOS arm64、Ubuntu 24.04 x64、Windows x64 です。

```sh
# 新しいディレクトリでのみ初期化
hajimu pkg init
hajimu pkg add hajimu_camera
hajimu pkg audit
```

既存プロジェクトは初期化せず、更新時は `hajimu pkg update hajimu_camera` を実行します。名前が見つからない場合は[公式一覧の更新と実行環境の準備](https://github.com/ReoShiozawa/hajimu/blob/main/docs/PACKAGE_MANAGEMENT_V2.md)を確認してください。

| macOS | Ubuntu 24.04 | Windows・MSYS2 UCRT64 |
|---|---|---|
| `brew install ffmpeg` | `apt install ffmpeg` | `pacman -S --needed mingw-w64-ucrt-x86_64-ffmpeg` |

ソースビルド用の開発ファイルも含みます。WindowsではUCRT64のbinをPATHに含めてください。

## 最初のプログラム

snapshot.png は新規ファイルにしてください。255はテスト映像で実際の機器を使用しません。実機はmacOS・Linuxでは番号、WindowsではDirectShowの機器名を指定します。

[examples/quickstart.jp](examples/quickstart.jp) をプロジェクト直下で `hajimu quickstart.jp` として実行します。

```jp
取り込む "hajimu_camera" として P
表示(P["指定撮影"](255,"snapshot.png",640,360))
```

出力例：

```text
真
```

## API

日本語名と英語名は同じ関数です。引数の順序も共通です。

| 日本語 | 英語と引数 |
|---|---|
| `撮影` | `capture(device, path)` |
| `指定撮影` | `capture_fit(device, path, width, height)` |
| `録画` | `record(device, path, seconds)` |
| `指定録画` | `record_fit(device, path, seconds, width, height, fps)` |
| `開始` | `open(device, width, height, fps)` |
| `カメラ一覧` | `list_devices()` |
| `次フレーム` | `read_frame(stream)` |
| `閉じる` | `close(stream)` |
| `エラー` | `last_error()` |

失敗時は次の操作の前に `P["エラー"]()` を確認してください。通常の戻り値が偽、空配列、0の場合と区別できます。制限とデータ形式は[技術資料](docs/usage.md)を参照してください。

## 開発とテスト

C++17、make、Python 3を使います。動画の検証には PATH 上の ffmpeg と ffprobe が必要です。リポジトリ直下で実行してください。

```sh
make
make test HAJIMU=/path/to/nihongo
make test-memory HAJIMU=/path/to/nihongo  # POSIX, 100000 synthetic frames
```

`make` の既定は all（ビルドのみ）。`make test` はビルド後、stress.py と tests/regression.py を順に実行します。
The default target only builds. Run `make test` for stress and regression checks.
Override `HAJIMU` and `PYTHON` as needed. The runtime is searched in ../../jp, ../../../jp and the current directory.

修正PRには、変更前に失敗して変更後に成功する最小の例を添えてください。[不具合報告](https://github.com/ReoShiozawa/hajimu_camera/issues/new)にはOS、はじむとパッケージの版、期待結果、実際の出力を記載し、認証情報や個人データは除いてください。

## ライセンス
[MIT License](LICENSE) © 2026 Reo Shiozawa。
[第三者の権利表示と再配布条件](THIRD_PARTY_NOTICES.txt)も参照してください。
