# USB keyboard + mouse test: boots Tenketsu with ONLY USB input devices attached to the xHCI controller,
# types with the USB keyboard and moves the USB mouse, and saves screenshots. Run after the main demo.
import json, os, socket, subprocess, sys, time
iso = sys.argv[1]
for f in ("/tmp/u.sock", "/tmp/userial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/udisk.img", "bs=1M", "count=16"], capture_output=True)
with open("/tmp/udisk.img", "r+b") as d: d.seek(510); d.write(bytes([0x55, 0xAA]))   # looks like a used disk: must NOT be formatted
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/udisk.img,format=raw,if=ide,index=0", "-boot", "d",
    "-m", "256", "-vga", "std", "-display", "none", "-serial", "file:/tmp/userial.log", "-rtc", "base=localtime",
    "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0,id=ukbd", "-device", "usb-mouse,bus=xhci.0,id=umouse",
    "-qmp", "unix:/tmp/u.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/u.sock"): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/u.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
for _ in range(900):
    if os.path.exists("/tmp/userial.log") and "crypto self-test" in open("/tmp/userial.log", errors="ignore").read(): break
    time.sleep(0.1)
time.sleep(4)
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def key(k, down):
    cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
def typ(t):
    for ch in t: tap(QC.get(ch, ch))
def shot(n): cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
def move(dx, dy):
    cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": dx}}, {"type": "rel", "data": {"axis": "y", "value": dy}}]); time.sleep(0.05)
shot("80-usb-boot")
tap("ret"); time.sleep(1.5)                       # unlock with the USB keyboard
for _ in range(12): move(-40, -30)                # USB mouse: to the top-left corner
for _ in range(10): move(30, 20)
time.sleep(0.5); shot("81-usb-mouse-moved")
tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
typ("lsusb\n"); time.sleep(1); typ("echo typed on a USB keyboard\n"); time.sleep(1)
shot("82-usb-keyboard")
q.terminate(); time.sleep(1)
print(open("/tmp/userial.log", errors="ignore").read())
