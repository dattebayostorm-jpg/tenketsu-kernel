# NVMe SSD test: boots Tenketsu with an NVMe SSD that is laid out like a Windows laptop's
# (GPT: EFI system + Microsoft reserved + Windows data), runs `nvme` and `nvme read` in the terminal,
# saves screenshots, and checks the SSD was left byte-for-byte unchanged (the driver is read-only).
import hashlib, json, os, socket, subprocess, sys, time
iso = sys.argv[1]
for f in ("/tmp/n.sock", "/tmp/nserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/ndisk.img", "bs=1M", "count=16"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/nvme.img", "bs=1M", "count=256"], capture_output=True)
layout = ("label: gpt\n"
          "size=100MiB, type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B, name=\"EFI system partition\"\n"
          "size=16MiB, type=E3C9E316-0B5C-4DB8-817D-F92DF00215AE, name=\"Microsoft reserved partition\"\n"
          "type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=\"Basic data partition\"\n")
print(subprocess.run(["sfdisk", "/tmp/nvme.img"], input=layout, text=True, capture_output=True).stdout)
with open("/tmp/nvme.img", "r+b") as d: d.seek(300000 * 512); d.write(b"TENKETSU NVME TEST SECTOR 300000 - read through our own driver")
before = hashlib.sha256(open("/tmp/nvme.img", "rb").read()).hexdigest()
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/ndisk.img,format=raw,if=ide,index=0", "-boot", "d",
    "-m", "256", "-vga", "std", "-display", "none", "-serial", "file:/tmp/nserial.log", "-rtc", "base=localtime",
    "-drive", "file=/tmp/nvme.img,format=raw,if=none,id=nv", "-device", "nvme,serial=TKNVME01,drive=nv",
    "-qmp", "unix:/tmp/n.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/n.sock"): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/n.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
for _ in range(900):
    if os.path.exists("/tmp/nserial.log") and "crypto self-test" in open("/tmp/nserial.log", errors="ignore").read(): break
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
typ("nvme\n"); time.sleep(1.5); typ("nvme read 300000\n"); time.sleep(1.5)
shot("83-nvme-ssd")
typ("clear\n"); time.sleep(0.5); typ("acpi\n"); time.sleep(1.5); shot("84-acpi")
typ("clear\n"); time.sleep(0.5); typ("memmap\n"); time.sleep(1.5); shot("88-memory-map")
typ("poweroff\n")                                  # ACPI power off: QEMU must exit by itself
off = False
for _ in range(150):
    if q.poll() is not None: off = True; break
    time.sleep(0.1)
if not off: q.terminate()
time.sleep(1)
after = hashlib.sha256(open("/tmp/nvme.img", "rb").read()).hexdigest()
log = open("/tmp/nserial.log", errors="ignore").read()
print("\n".join(l for l in log.splitlines() if l.startswith("nvme")))
print("\n".join(l for l in log.splitlines() if l.startswith("acpi")))
print("NVMe SSD unchanged:", before == after)
print("Powered off by Tenketsu (ACPI):", off)
