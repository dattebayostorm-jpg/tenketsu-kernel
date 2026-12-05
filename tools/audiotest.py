# HD Audio test: boots Tenketsu with an Intel HD Audio controller + codec whose output QEMU records into a WAV file,
# plays a 440 Hz tone from the terminal, then measures the recording: is there sound, and what pitch is it?
import json, os, socket, struct, subprocess, sys, time, wave
iso = sys.argv[1]
for f in ("/tmp/a.sock", "/tmp/aserial.log", "/tmp/tk.wav"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/adisk.img", "bs=1M", "count=16"], capture_output=True)
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/adisk.img,format=raw,if=ide,index=0", "-boot", "d",
    "-m", "256", "-vga", "std", "-display", "none", "-serial", "file:/tmp/aserial.log", "-rtc", "base=localtime",
    "-audiodev", "wav,id=snd0,path=/tmp/tk.wav", "-device", "intel-hda", "-device", "hda-output,audiodev=snd0",
    "-qmp", "unix:/tmp/a.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/a.sock"): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/a.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
for _ in range(900):
    if os.path.exists("/tmp/aserial.log") and "crypto self-test" in open("/tmp/aserial.log", errors="ignore").read(): break
    time.sleep(0.1)
time.sleep(4)
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
def typ(t):
    for ch in t: tap(QC.get(ch, ch))
tap("ret"); time.sleep(1.5)
tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
typ("sound\n"); time.sleep(1); typ("tone 440\n"); time.sleep(2.5); typ("tone 880\n"); time.sleep(2.5)
cmd("screendump", filename="/tmp/87-audio.ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/87-audio.ppm", "shots/87-audio.png"])
q.terminate(); time.sleep(2)
log = open("/tmp/aserial.log", errors="ignore").read()
print("\n".join(l for l in log.splitlines() if l.startswith("audio")))
try:
    w = wave.open("/tmp/tk.wav"); rate, ch, n = w.getframerate(), w.getnchannels(), w.getnframes()
    data = struct.unpack("<%dh" % (n * ch), w.readframes(n))
    left = data[::ch]
    loud = [i for i, v in enumerate(left) if abs(v) > 1000]
    print("WAV: rate", rate, "frames", n, "loud samples", len(loud))
    if loud:
        seg = left[loud[0]:loud[-1]]
        W = 4410                                         # 0.1 s windows: pitch timeline
        tl = []
        for k in range(0, len(seg) - W, W):
            a = seg[k:k + W]; up = [m for m in range(1, W) if a[m - 1] < 0 <= a[m]]
            tl.append(round(44100 * (len(up) - 1) / (up[-1] - up[0])) if len(up) > 2 else 0)
        print("pitch every 0.1 s:", tl)
        near = lambda f: sum(1 for x in tl if abs(x - f) <= f * 0.03)
        print("windows at 440 Hz: %d, at 880 Hz: %d" % (near(440), near(880)))
        print("HD Audio tone OK:", near(440) >= 3 and near(880) >= 3)
        import shutil; shutil.copy('/tmp/tk.wav', 'shots/tk.wav')
    else:
        print("HD Audio tone OK: False (silence)")
except Exception as e:
    print("WAV read failed:", e)
