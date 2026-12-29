"""POSIX synthetic stream: sample RSS in KiB without retaining past frames."""
import os
import pathlib
import subprocess
import sys
import tempfile
import time

root = pathlib.Path(__file__).resolve().parents[1]
runtime = pathlib.Path(sys.argv[1]).resolve()
frames = int(os.environ.get("FRAMES", "100000"))
assert frames >= 10000
with tempfile.TemporaryDirectory() as tmp:
    script = pathlib.Path(tmp) / "memory.jp"
    script.write_text(f'''
取り込む "{root}/hajimu_camera.hjp" として P
var stream=P["open"](255,160,120,30)
var i=0
var valid=0
while i<{frames}:
    var frame=P["read_frame"](stream)
    if len(frame)==76800:
        valid+=1
    end
    i+=1
end
print(valid)
print(P["close"](stream))
''', encoding="utf-8")
    start = time.monotonic()
    samples = []
    with subprocess.Popen([runtime, script], cwd=tmp, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True) as proc:
        try:
            while proc.poll() is None:
                rows = subprocess.check_output(["ps", "-axo", "pid=,ppid=,rss="], text=True)
                parent = child = 0
                for row in rows.splitlines():
                    pid, ppid, rss = map(int, row.split())
                    if pid == proc.pid:
                        parent = rss
                    if ppid == proc.pid:
                        child += rss
                if parent and child:
                    samples.append((parent, child))
                    assert parent + child <= 256*1024, samples[-1]
                assert time.monotonic()-start < 300, "timeout"
                time.sleep(0.1)
        finally:
            if proc.poll() is None:
                proc.kill()
        output = proc.communicate(timeout=10)[0]
        assert proc.returncode == 0 and output.splitlines() == [str(frames), "真"], output[:500]
    assert len(samples)>=6, "increase FRAMES for more samples"
    print(f"{frames} frames in {time.monotonic()-start:.2f}s, {len(samples)} RSS samples")
    for name,values in zip(("runtime","ffmpeg"),zip(*samples)):
        warm = max(values[:len(values)//3])
        print(f"{name}: warm peak={warm}, peak={max(values)} KiB")
        assert max(values)-warm <= 32*1024
    print("combined peak KiB:", max(map(sum,samples)))
