# hajimu_camera

FFmpegによるカメラの静止画保存。PATHにffmpegが必要。255はテスト映像。macOS/Linuxでは機器番号、WindowsではDirectShow機器名を渡します。上書き不可、10秒で打ち切ります。

C++17 と make でビルド。失敗時は直後の `エラー()` / `last_error()` で確認してください。

```jp
取り込む "hajimu_camera" として P
表示(P["撮影"](255,"shot.png"))
P["capture"](255,"shot.png")
表示(P["last_error"]() != "")
```

検証: `python3 stress.py camera /path/to/nihongo`。
