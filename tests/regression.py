"""はじむ v1.5.2 の公開 API を一時ディレクトリでテストする。"""
import os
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


with tempfile.TemporaryDirectory() as tmp:
    d = pathlib.Path(tmp)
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
    if os.name=="posix":
        # 異常終了と途中出力を模擬。失敗時にはユーザーの保存先を一切残さない。
        stub=d / "ffmpeg"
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
