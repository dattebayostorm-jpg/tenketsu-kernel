# SATA (AHCI) test: boots Tenketsu with a SATA disk on an AHCI controller, that is laid out like a Windows laptop's
# (GPT: EFI system + Microsoft reserved + Windows data), runs `sata` and `sata read` in the terminal,
# saves screenshots, and checks the disk was left byte-for-byte unchanged (the driver is read-only).
import hashlib, json, os, socket, subprocess, sys, time
iso = sys.argv[1]
for f in ("/tmp/s.sock", "/tmp/sserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/sdisk.img", "bs=1M", "count=16"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/sata.img", "bs=1M", "count=256"], capture_output=True)
layout = ("label: gpt\n"
          "size=100MiB, type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B, name=\"EFI system partition\"\n"
          "size=16MiB, type=E3C9E316-0B5C-4DB8-817D-F92DF00215AE, name=\"Microsoft reserved partition\"\n"
          "type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=\"Basic data partition\"\n")
print(subprocess.run(["sfdisk", "/tmp/sata.img"], input=layout, text=True, capture_output=True).stdout)
with open("/tmp/sata.img", "r+b") as d: d.seek(300000 * 512); d.write(b"TENKETSU SATA TEST SECTOR 300000 - read through our own driver")
before = hashlib.sha256(open("/tmp/sata.img", "rb").read()).hexdigest()
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/sdisk.img,format=raw,if=ide,index=0", "-boot", "d",
    "-m", "256", "-vga", "std", "-display", "none", "-serial", "file:/tmp/sserial.log", "-rtc", "base=localtime",
    "-device", "ahci,id=ahci", "-drive", "file=/tmp/sata.img,format=raw,if=none,id=sd", "-device", "ide-hd,drive=sd,bus=ahci.0,serial=TKSATA01",
    "-qmp", "unix:/tmp/s.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/s.sock"): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/s.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
for _ in range(900):
    if os.path.exists("/tmp/sserial.log") and "crypto self-test" in open("/tmp/sserial.log", errors="ignore").read(): break
    time.sleep(0.1)
time.sleep(4)
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def key(k, down):
    cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
def typ(t):
    for ch in t: tap(QC.get(ch, ch))
def shot(n): cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
tap("ret"); time.sleep(1.5)
tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
typ("sata\n"); time.sleep(1.5); typ("sata read 300000\n"); time.sleep(1.5)
shot("92-sata-disk")
typ("clear\n"); time.sleep(0.5); typ("./threads\n"); time.sleep(4); typ("tasks\n"); time.sleep(1); shot("93-threads")
typ("poweroff\n")                                  # ACPI power off: QEMU must exit by itself
off = False
for _ in range(150):
    if q.poll() is not None: off = True; break
    time.sleep(0.1)
if not off: q.terminate()
time.sleep(1)
after = hashlib.sha256(open("/tmp/sata.img", "rb").read()).hexdigest()
log = open("/tmp/sserial.log", errors="ignore").read()
print("\n".join(l for l in log.splitlines() if l.startswith("sata")))
print("\n".join(l for l in log.splitlines() if l.startswith("acpi")))
print("SATA disk unchanged:", before == after)
print("\n".join(l for l in log.splitlines() if "thread" in l))
print("Threads OK:", "counter = 400000  (correct: threads OK)" in log and log.count("task: thread exited") >= 4)
print("SATA read OK:", "sata: read sector text TENKETSU SATA TEST SECTOR" in log)
print("Powered off by Tenketsu (ACPI):", off)
