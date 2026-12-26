# hajimu_camera の仕様と使用例

[READMEに戻る](../README.md)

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
