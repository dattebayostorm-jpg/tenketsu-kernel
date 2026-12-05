# Boots Tenketsu through real UEFI firmware (OVMF) using ONLY Tenketsu Boot (no GRUB), then takes screenshots.
import json, os, socket, subprocess, time
for f in ("/tmp/b.sock", "/tmp/bserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/bdisk.img", "bs=1M", "count=16"], capture_output=True)
fw = next(p for p in ("/usr/share/ovmf/OVMF.fd", "/usr/share/OVMF/OVMF_CODE.fd", "/usr/share/qemu/OVMF.fd") if os.path.exists(p))
q = subprocess.Popen(["qemu-system-x86_64", "-machine", "pc", "-bios", fw, "-m", "256", "-vga", "std", "-display", "none",
    "-drive", "file=/tmp/bdisk.img,format=raw,if=ide,index=0", "-drive", "file=build/esp.img,format=raw,if=ide,index=1",
    "-serial", "file:/tmp/bserial.log", "-rtc", "base=localtime", "-qmp", "unix:/tmp/b.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/b.sock"): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/b.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
def shot(n): cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
time.sleep(6); shot("90-tenketsu-boot-uefi")
for _ in range(600):
    if "crypto self-test" in open("/tmp/bserial.log", errors="ignore").read(): break
    time.sleep(0.1)
time.sleep(5); shot("91-booted-by-tenketsu-boot")
q.terminate(); time.sleep(1)
log = open("/tmp/bserial.log", errors="ignore").read(); print(log)
print("ACPI via Tenketsu Boot:", "tkboot: found the ACPI tables" in log and "acpi: RSDP found" in log)
print("Memory map via Tenketsu Boot:", "memory: firmware map regions" in log and "memory: kernel in free RAM" in log)
