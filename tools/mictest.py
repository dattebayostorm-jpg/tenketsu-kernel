# Microphone test: boots Tenketsu with an Intel HD Audio controller and a codec that has a microphone input
# (QEMU's hda-micro). QEMU's "none" audio backend feeds silence at real-time speed, so this checks that the
# driver finds the microphone path and that the input stream really captures by DMA (about 2 seconds of bytes).
# It cannot check what the sound is: there is no real microphone in CI.
import json, os, socket, subprocess, sys, time
iso = sys.argv[1]
for f in ("/tmp/m.sock", "/tmp/mserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/mdisk.img", "bs=1M", "count=16"], capture_output=True)
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/mdisk.img,format=raw,if=ide,index=0", "-boot", "d",
    "-m", "256", "-smp", "4", "-vga", "std", "-display", "none", "-serial", "file:/tmp/mserial.log", "-rtc", "base=localtime",
    "-audiodev", "none,id=snd0", "-device", "intel-hda", "-device", "hda-micro,audiodev=snd0",
    "-qmp", "unix:/tmp/m.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/m.sock"): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/m.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
for _ in range(900):
    if os.path.exists("/tmp/mserial.log") and "crypto self-test" in open("/tmp/mserial.log", errors="ignore").read(): break
    time.sleep(0.1)
time.sleep(4)
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
def typ(t):
    for ch in t: tap(QC.get(ch, ch))
def shot(n): cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
tap("ret"); time.sleep(1.5)
tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
typ("cpus\n"); time.sleep(1); shot("94-cpu-cores"); typ("clear\n"); time.sleep(0.5); typ("mic\n"); time.sleep(1); typ("record\n"); time.sleep(3.5); typ("playback\n"); time.sleep(3)
cmd("screendump", filename="/tmp/89-microphone.ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/89-microphone.ppm", "shots/89-microphone.png"])
q.terminate(); time.sleep(2)
log = open("/tmp/mserial.log", errors="ignore").read()
lines = [l for l in log.splitlines() if l.startswith("audio")]
print("\n".join(lines))
got = 0
for l in lines:
    if l.startswith("audio: recorded bytes "): got = int(l.split()[-1])
print("microphone path found:", any("microphone ready" in l for l in lines))
print("captured bytes:", got, "(2 s at 48 kHz 16-bit stereo = 384000)")
print("\n".join(l for l in log.splitlines() if l.startswith("smp")))
print("All 4 CPU cores online:", "smp: CPU cores online 4" in log)
print("Microphone capture OK:", any("microphone ready" in l for l in lines) and 300000 <= got <= 480000)
