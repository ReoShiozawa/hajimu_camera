# hajimu_camera の仕様と使用例

`エラー情報 / error_info()` はエラーがなければ `[]`、あれば
`["hajimu_camera", 種別, コード, 説明]` を返します。種別は "operation"、個別コードのない場合は空文字列です。
通常のAPIを次に呼び出す前に取得してください。`last_error()` と同様、照会だけではエラーは消えません。

[READMEに戻る](../README.md)

## 録画 / Recording (v0.3.0)

```jp
取り込む "hajimu_camera" として C
表示(C["録画"](255,"sample.mp4",3))
表示(C["record_fit"](255,"wide.mp4",2,640,360,24))
```

録画(device, path, 秒) は640×480・25 fps、指定録画(device, path, 秒, 幅, 高さ, fps) は
偶数の幅2～1920、高さ2～1080、整数1～60 fps。秒数は整数1～60。
機器を新たに開く同期処理です。open のハンドルではなく機器番号・機器名を指定し、
同じ実機の既存ストリームは先に閉じてください。入力255は実時間に同期しない合成映像です。
縦横比を保って黒余白を付けた無音MP4（MPEG-4 Part 2、yuv420p）を作ります。

保存先は既存フォルダー内の新規 .mp4 のみ。成功は真、失敗時は直後にエラー()を確認。
録画と再デコードの制限時間はそれぞれ指定秒数＋10秒。途中切断で枚数不足、256 MiB超過、
変換失敗、保存先の競合時は公開しません。一時領域と保存先の両方に空き容量が必要です。

record(device, path, seconds) uses 640×480 at 25 fps. record_fit adds width, height and fps
in that order. Use 1–60 whole seconds, even dimensions from 2×2 to 1920×1080, and 1–60 integer fps.
Pass a device, not an open stream. This blocking call opens a new input. Device 255 generates
synthetic video without wall-clock pacing. Output is silent MPEG-4 Part 2 in MP4 with black padding.
Both capture and decode verification have separate deadlines of seconds + 10 s.
Only a successful decode with exactly seconds × fps frames and a file at most 256 MiB is accepted.
The plugin stages privately, then copies and syncs in the destination directory and publishes
without replacement. Use a fresh .mp4 path. On failure check last_error() immediately.

動画試験 / Tests: `make test` uses ffprobe and ffmpeg on synthetic clips.
On POSIX, `TEST_TIMEOUT=1 make test` also exercises stalled input and cleanup.

## カメラ一覧 / Device discovery (v0.3.0)

`C["カメラ一覧"]()` / `C["list_devices"]()` は [[機器指定値, 表示名], ...] を返します。
先頭列を open や capture に渡します。macOS は AVFoundation 番号、Linux は videoN の N、
Windows は DirectShow 名。テスト映像 255 は含めません。空配列は候補なし、失敗は直後のエラー()で確認します。
一覧は撮影可能性を保証しません。Linux の sysfs にはメタデータ用ノードも含まれる場合があります。

Each row is [device, label]. Pass the first value to open or capture. On macOS and Windows
FFmpeg lists AVFoundation indices or DirectShow names (10 s, 1 MiB stderr limit).
Linux reads /sys/class/video4linux names, including possible non-capture nodes.
Discovery does not open a stream or guarantee access. Empty means no candidates;
check last_error() on failure. Synthetic input 255 is excluded.

## 負荷検証 / Memory test

`make test` は模擬ログと仮の sysfs を使い、実機を列挙せず検証します。
`make test-memory` は POSIX の ps で本体と子プロセスの RSS を約0.1秒間隔で計測します。
合成映像 160×120、30 fps 設定で10万枚を実時間より速く処理し、過去の配列は保持しません。
合計256 MiB以下、各プロセスのピークが最初の1/3のピークから32 MiB以内を合格条件とします。
これは試験の判定基準で、強制的なメモリ制限ではありません。

Use `FRAMES=200000 make test-memory` to increase the synthetic frame count (300 s deadline).
The test samples runtime and child RSS roughly every 100 ms without retaining frame history.
It checks a combined 256 MiB ceiling and at most 32 MiB growth per process above the first
third's peak. This is a sampled regression budget, not an enforced cap or a real-time soak.
Keeping returned int32 arrays costs 16 bytes per pixel per frame in addition to the plugin's
4-byte-per-pixel stream buffer. Device tests use fixtures only.

## 連続取得 / Continuous capture (v0.3.0)

開始は FFmpeg を1回起動しハンドルを返します。機器の利用可否は初回取得まで確定しません。
幅・高さは各 1～4096、合計 1600 万画素以下、出力 fps は整数 1～60、同時に最大8本。
次フレームは左上から行順の RGBA（黒余白、幅×高さ×4 個の 0～255 の int32 数値配列）。
配列は毎回独立し、保持するとメモリを消費します。順次取得であり最新フレームの保証はありません。
読込途中の切断・10秒のタイムアウト時は自動で閉じます。失敗時は直後にエラー()を確認。
正常終了・途中での打ち切り時は閉じるを呼んでください。

Install FFmpeg on PATH. Use 255 for synthetic video, a device number on macOS/Linux,
or a DirectShow name on Windows. open starts one process; the first read may still fail.
Use integer dimensions 1..4096 (at most 16 million pixels), output fps 1..60 and at most
eight streams. Frames are independent int32 vectors of RGBA samples (0..255), top row
first, no stride padding, black letterboxing. Reads are sequential, not latest-only.
The fps filter may drop or repeat frames; synthetic video is not wall-clock paced.
Read failures including a 10-second timeout close the stream automatically. Check
last_error() immediately. Always close on success or early exit.

```jp
取り込む "hajimu_camera" として C
取り込む "hajimu_image" として I
var stream = C["開始"](255,320,240,15)
if C["last_error"]() == "":
    var frame = C["次フレーム"](stream)
    if C["エラー"]() == "":
        C["close"](stream)
        var pic = I["from_rgba"](320,240,frame)
        I["矩形"](pic,20,20,80,60,"red",2)
        print(I["size"](pic))
        I["閉じる"](pic)
    end
end
```

結合テストとタイムアウト試験 / Integration and POSIX timeout tests:

```sh
make
TEST_TIMEOUT=1 IMAGE_PLUGIN=../image/hajimu_image.hjp python3 tests/regression.py /path/to/nihongo
```

## 静止画 / Still capture

FFmpegによるカメラの静止画保存。PATHにffmpegが必要。255はテスト映像。macOS/Linuxでは機器番号、WindowsではDirectShow機器名を渡します。上書き不可、10秒で打ち切ります。

C++17 と make でビルド。失敗時は直後の `エラー()` / `last_error()` で確認してください。

```jp
取り込む "hajimu_camera" として P
表示(P["撮影"](255,"shot.png"))
P["capture"](255,"shot.png")
表示(P["last_error"]() != "")
```

検証: `python3 stress.py camera /path/to/nihongo`。

指定撮影/capture_fit(255,"square.png",160,160) は幅・高さを1～4096で指定します。縦横比を維持し、余白は黒で埋めます。

完成した PNG だけを保存先に公開します。FFmpeg は専用の一時フォルダーに書き出すので、途中の失敗で不完全な画像を残したり、保存直前に作られた同名ファイルを上書きしたりしません。.PNG、空白・% を含む名前、Windows のドライブ付きパスにも対応します。
