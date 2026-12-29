"""はじむ v1.5.2 の公開 API を一時ディレクトリでテストする。"""
import os
import json
import shutil
import pathlib
import subprocess
import sys
import textwrap
import tempfile
ROOT = pathlib.Path(__file__).resolve().parents[1]
RUNTIME = pathlib.Path(sys.argv[1]).resolve()
PLUGIN = pathlib.Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else ROOT / "hajimu_camera.hjp"


def run(cwd, source, expected, *, env=None):
    program = cwd / "regression.jp"
    program.write_text(f'取り込む "{PLUGIN.as_posix()}" として P\n' + textwrap.dedent(source), encoding="utf-8")
    r = subprocess.run([RUNTIME, program], cwd=cwd, env=env,
                       capture_output=True, encoding="utf-8", timeout=60)
    assert not r.returncode and r.stdout.splitlines() == expected, (r.stdout, r.stderr, expected)
    assert "Broken pipe" not in r.stderr, r.stderr


with tempfile.TemporaryDirectory() as tmp:
    d = pathlib.Path(tmp)
    import shlex
    exe=d / ("devices.exe" if os.name=="nt" else "devices")
    subprocess.run([*shlex.split(os.environ.get("CXX","c++")), "-std=c++17",
                    ROOT/"tests/devices.cpp", "-o", exe], check=True)
    subprocess.run([exe], cwd=d, check=True, timeout=10)
    if sys.platform=="darwin":
        fake=d/"ffmpeg"
        fake.write_text("""#!/bin/sh
test "$*" = "-nostdin -hide_banner -f avfoundation -list_devices true -i " || exit 2
echo '[AVFoundation indev @ abc] AVFoundation video devices:' >&2
echo '[AVFoundation indev @ abc] [4] テスト機器' >&2
echo '[AVFoundation indev @ abc] AVFoundation audio devices:' >&2
echo '[AVFoundation indev @ abc] [0] Mic' >&2
exit 1
""")
        fake.chmod(0o700)
        run(d, '''
        var rows=P["カメラ一覧"]()
        print(len(rows))
        print(rows[0][0])
        print(rows[0][1])
        print(len(P["list_devices"]()))
        ''', ["1","4","テスト機器","1"], env=dict(os.environ, PATH=str(d)))
        fake.unlink()
    run(d, """
    var stream=P["開始"](255,64,64,10)
    var first=P["read_frame"](stream)
    var count=0
    while count<10:
        var frame=P["次フレーム"](stream)
        print(len(frame))
        count+=1
    end
    print(P["閉じる"](stream))
    print(first[0])
    print(first[3])
    var changes=0
    var i=0
    while i<16384:
        if first[i]!=frame[i]:
            changes+=1
        end
        i+=1
    end
    print(changes>0)
    P["read_frame"](stream)
    print(P["エラー"]()!="")
    P["close"](stream)
    print(P["last_error"]()!="")
    """, ["16384"]*10+["真","0","255","真","真","真"])
    for args in ["255,0,20,10","255,4096,4096,25","255,20,20,61","255,20,20,1.5"]:
        run(d, f'P["open"]({args})\nprint(P["last_error"]()!="")', ["真"])
    if os.environ.get("IMAGE_PLUGIN"):
        image=pathlib.Path(os.environ["IMAGE_PLUGIN"]).resolve()
        run(d, f'''
        取り込む "{image.as_posix()}" として I
        var stream=P["open"](255,81,61,15)
        var pic=I["from_rgba"](81,61,P["次フレーム"](stream))
        print(P["close"](stream))
        print(I["size"](pic))
        print(I["塗り矩形"](pic,10,10,8,8,"blue"))
        var other=I["load_bytes"](I["encode"](pic,"png"))
        print(I["pixel"](other,12,12))
        I["close"](pic)
        I["close"](other)
        ''', ["真","[81, 61]","真","[0, 0, 255, 255]"])
    # 入力は合成テスト映像のみ。機器名や物理カメラには触れない。
    dest = "-測定 50%.PNG"
    run(d, f'''
    print(P["capture_fit"](255,"{dest}",64,48))
    P["capture"](255,"{dest}")
    print(P["last_error"]()!="")
    ''', ["真", "真"])
    png=(d / dest).read_bytes()
    assert png[16:24]==bytes.fromhex("0000004000000030")
    assert png[-8:]==bytes.fromhex("49454e44ae426082")
    clip="-動画 50%.MP4"
    run(d, f'''
    print(P["指定録画"](255,"{clip}",2,160,90,12))
    print(P["last_error"]())
    print(P["record"](255,"default.mp4",1))
    print(P["last_error"]())
    ''', ["真","","真",""])
    for name,w,h,fps,seconds in [(clip,160,90,12,2),("default.mp4",640,480,25,1)]:
        info=json.loads(subprocess.check_output([
            "ffprobe","-v","error","-count_frames","-show_streams","-of","json",str(d/name)
        ],timeout=20))
        video,=info["streams"]
        assert video["codec_type"]=="video" and video["codec_name"]=="mpeg4"
        assert (video["width"],video["height"])==(w,h)
        assert video["avg_frame_rate"]==f"{fps}/1"
        assert int(video["nb_read_frames"])==fps*seconds
        assert abs(float(video["duration"])-seconds)<0.001
    raw=subprocess.check_output(["ffmpeg","-v","error","-i",str(d/clip),"-pix_fmt","rgb24",
                                 "-f","rawvideo","pipe:1"], timeout=20)
    frame_size=160*90*3
    assert len(raw)==24*frame_size and raw[:frame_size]!=raw[-frame_size:]
    original=(d/clip).read_bytes()
    for call in [f'"録画"](255,"{clip}",1)','"record"](255,"bad.mp4",0)',
                 '"record"](255,"bad.mp4",61)','"record"](255,"bad.avi",1)',
                 '"record_fit"](255,"bad.mp4",1,31,32,25)',
                 '"record_fit"](255,"bad.mp4",1,32,32,0)']:
        run(d, f'P[{call}\nprint(P["last_error"]()!="")', ["真"])
    assert (d/clip).read_bytes()==original and not list(d.glob("bad.mp4"))
    assert not (d/"bad.avi").exists()
    if os.name=="posix":
        # 異常終了と途中出力を模擬。失敗時にはユーザーの保存先を一切残さない。
        stub=d / "ffmpeg"
        stub.write_text("""#!/bin/sh
for last do :; done
case "$last" in
  */clip.mp4)
    case "$MODE" in
      short) cp default.mp4 "$last"; exit $? ;;
      broken) printf truncated > "$last"; exit 0 ;;
      failed) printf incomplete > "$last"; exit 1 ;;
      stall) exec sleep 30 ;;
      race) printf original > protected.mp4 ;;
    esac ;;
esac
exec "$REAL_FFMPEG" "$@"
""")
        stub.chmod(0o700)
        for mode in ["short","broken","failed","race"]+(["stall"] if os.environ.get("TEST_TIMEOUT") else []):
            env=dict(os.environ, PATH=str(d)+os.pathsep+os.environ["PATH"], TMPDIR=str(d),
                     REAL_FFMPEG=shutil.which("ffmpeg"),MODE=mode)
            expected_error={"short":"録画フレーム数が不正です / incomplete recording",
                            "race":"保存先を確認してください","stall":"撮影タイムアウト"}.get(mode)
            run(d, '''
            P["録画"](255,"protected.mp4",2)
            ''' + ('print(P["エラー"]())' if expected_error else 'print(P["エラー"]()!="")'),
                [expected_error or "真"], env=env)
            if mode=="race":
                assert (d/"protected.mp4").read_bytes()==b"original"
                (d/"protected.mp4").unlink()
            else:
                assert not (d/"protected.mp4").exists()
            assert not list(d.glob("hajimu-camera-*")) and not list(d.glob(".hjp-*"))
        (d/"link.mp4").symlink_to("absent.mp4")
        run(d, 'P["record"](255,"link.mp4",1)\nprint(P["last_error"]()!="")', ["真"])
        assert (d/"link.mp4").is_symlink() and not (d/"absent.mp4").exists()
        stub.write_text("#!/bin/sh\necho $$ > child.pid\nprintf abc\n"
                        'if [ "$STALL" = 1 ]; then exec sleep 30; fi\n')
        stub.chmod(0o700)
        env=dict(os.environ, PATH=str(d)+os.pathsep+os.environ["PATH"])
        for stall in (["0","1"] if os.environ.get("TEST_TIMEOUT") else ["0"]):
            message="撮影タイムアウト / frame timeout" if stall=="1" else "映像が終了しました / incomplete frame"
            run(d, '''
            var stream=P["open"](255,20,20,10)
            P["read_frame"](stream)
            print(P["last_error"]())
            P["close"](stream)
            print(P["last_error"]()!="")
            ''', [message,"真"], env=dict(env, STALL=stall))
            try:
                os.kill(int((d/"child.pid").read_text()),0)
            except ProcessLookupError:
                pass
            else:
                raise AssertionError("child still running")
        for status in [1,0]:
            stub.write_text("#!/bin/sh\nfor last do :; done\nprintf x > \"$last\"\nexit "+str(status)+"\n")
            stub.chmod(0o700)
            env=dict(os.environ, PATH=str(d)+os.pathsep+os.environ["PATH"], TMPDIR=str(d))
            run(d, '''
    P["capture"](255,"failure.png")
    print(P["last_error"]()!="")
    ''', ["真"], env=env)
            assert not (d/"failure.png").exists()
            assert not list(d.glob("hajimu-camera-*")) and not list(d.glob(".hjp-*"))
print("PASS public API regressions")
