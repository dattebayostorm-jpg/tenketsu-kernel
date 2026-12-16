# Installs Tenketsu onto a blank disk, then boots that disk alone under OVMF (Tenketsu Boot, no GRUB).
# Also checks a Windows-style disk is left byte-for-byte unchanged when the installer is not given the
# second confirmation.
import hashlib, json, os, socket, subprocess, sys, time
iso = sys.argv[1]
for f in ("/tmp/i.sock", "/tmp/iserial.log", "/tmp/i2.sock", "/tmp/i2serial.log"):
    if os.path.exists(f): os.remove(f)
os.makedirs("shots", exist_ok=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/isys.img", "bs=1M", "count=16"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/iblank.img", "bs=1M", "count=192"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/iwin.img", "bs=1M", "count=64"], capture_output=True)
layout = ("label: gpt\n"
          "size=16MiB, type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B, name=\"EFI system partition\"\n"
          "size=16MiB, type=E3C9E316-0B5C-4DB8-817D-F92DF00215AE, name=\"Microsoft reserved partition\"\n"
          "type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=\"Basic data partition\"\n")
print(subprocess.run(["sfdisk", "/tmp/iwin.img"], input=layout, text=True, capture_output=True).stdout)
win_before = hashlib.sha256(open("/tmp/iwin.img", "rb").read()).hexdigest()
def src_state():   # the boot stick may gain tenketsu/bootlog.txt (boot log); its boot files and FAT must stay intact
    import subprocess as sp
    h = [hashlib.sha256(sp.run(["mtype", "-i", "build/esp.img", f], capture_output=True).stdout).hexdigest() for f in ("::/EFI/BOOT/BOOTX64.EFI", "::/tenketsu/kernel.elf")]
    return h + [sp.run(["fsck.fat", "-n", "build/esp.img"], capture_output=True).returncode in (0, 1)]
src_before = src_state()
win_mb = os.path.getsize("/tmp/iwin.img") // (1024 * 1024)

# -cdrom already occupies IDE index 2 (secondary master). The boot files go on a USB stick,
# which is where the installer looks first. The empty disk is the secondary slave; the Windows
# disk is the primary slave. The primary master is the disk Tenketsu itself is using.
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso,
    "-drive", "file=/tmp/isys.img,format=raw,if=ide,index=0",
    "-drive", "file=/tmp/iwin.img,format=raw,if=ide,index=1",
    "-drive", "file=/tmp/iblank.img,format=raw,if=ide,index=3",
    "-device", "qemu-xhci,id=xhci",
    "-drive", "if=none,id=stick,format=raw,file=build/esp.img",
    "-device", "usb-storage,bus=xhci.0,drive=stick",
    "-boot", "d", "-m", "256", "-vga", "std", "-display", "none",
    "-serial", "file:/tmp/iserial.log", "-rtc", "base=localtime",
    "-qmp", "unix:/tmp/i.sock,server,nowait"])
for _ in range(100):
    if os.path.exists("/tmp/i.sock"): break
    if q.poll() is not None:
        print("qemu exited before QMP:", q.returncode)
        sys.exit(1)
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect("/tmp/i.sock"); f = s.makefile("rw")
def cmd(c, **a):
    f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r: return r
f.readline(); cmd("qmp_capabilities")
def log():
    return open("/tmp/iserial.log", errors="ignore").read() if os.path.exists("/tmp/iserial.log") else ""
for _ in range(900):
    if "crypto self-test" in log(): break
    time.sleep(0.1)
time.sleep(4)
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def key(k, down):
    cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.04); key(k, False); time.sleep(0.06)
def typ(t):
    for ch in t: tap(QC.get(ch, ch))
def shot(n):
    cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.5)
    subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
tap("ret"); time.sleep(1.2)
tap("meta_l"); time.sleep(0.8); typ("terminal"); tap("ret"); time.sleep(1.2)
# A Windows disk must not change unless the user types the second confirmation.
typ("install-tenketsu efi efi system partition %d\n" % win_mb)
for _ in range(80):
    if "install: refused" in log(): break
    time.sleep(0.25)
time.sleep(0.4)
typ("install-tenketsu blank\n")
for _ in range(720):                                 # up to 6 minutes: the kernel is copied off the USB stick
    if "install: done" in log() or "install: failed" in log(): break
    time.sleep(0.5)
time.sleep(0.8); shot("94-installer")
typ("poweroff\n")
off = False
for _ in range(200):
    if q.poll() is not None: off = True; break
    time.sleep(0.1)
if not off: q.terminate()
time.sleep(1)
text = log()
print("\n".join(l for l in text.splitlines() if l.startswith("install:")))
win_after = hashlib.sha256(open("/tmp/iwin.img", "rb").read()).hexdigest()
src_after = src_state()
print("Windows disk unchanged:", win_before == win_after)
print("Source ESP unchanged:", src_before == src_after)
print("Refused Windows disk:", "install: refused" in text and "Windows" in text)
print("Install done:", "install: done" in text)

def rd(b, o, n):
    return int.from_bytes(b[o:o + n], "little")
disk = open("/tmp/iblank.img", "rb").read()
gpt_ok = fat_ok = files_ok = tk_ok = False
why = "disk is still empty"
if len(disk) > 1024 and disk[512:520] == b"EFI PART":
    elba = rd(disk, 512 + 72, 8)
    ents = disk[elba * 512:elba * 512 + 256]
    esp = rd(ents, 32, 8); data = rd(ents, 128 + 32, 8)
    if esp * 512 + 90 < len(disk) and disk[esp * 512 + 82:esp * 512 + 90] == b"FAT32   ":
        fat_ok = True
        chunk = disk[esp * 512:esp * 512 + 2 * 1024 * 1024]
        files_ok = b"BOOTX64" in chunk and b"KERNEL" in chunk and b"TENKETSU" in chunk and b"EFI" in chunk
    if data * 512 + 4 <= len(disk) and disk[data * 512:data * 512 + 4] == b"TKS2":
        tk_ok = True
    gpt_ok = True
    why = "esp LBA %d data LBA %d" % (esp, data)
else:
    why = "no GPT header"
print("GPT on the blank disk:", gpt_ok, why)
print("FAT32 ESP:", fat_ok, "boot files named:", files_ok, "TKFS2:", tk_ok)

booted = False
if "install: done" in text and gpt_ok:
    fw = next(p for p in ("/usr/share/ovmf/OVMF.fd", "/usr/share/OVMF/OVMF_CODE.fd", "/usr/share/qemu/OVMF.fd") if os.path.exists(p))
    q2 = subprocess.Popen(["qemu-system-x86_64", "-machine", "pc", "-bios", fw, "-m", "256", "-vga", "std", "-display", "none",
        "-drive", "file=/tmp/iblank.img,format=raw,if=ide,index=0",
        "-serial", "file:/tmp/i2serial.log", "-rtc", "base=localtime",
        "-qmp", "unix:/tmp/i2.sock,server,nowait"])
    for _ in range(100):
        if os.path.exists("/tmp/i2.sock"): break
        time.sleep(0.1)
    s2 = socket.socket(socket.AF_UNIX); s2.connect("/tmp/i2.sock"); f2 = s2.makefile("rw")
    def cmd2(c, **a):
        f2.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f2.flush()
        while True:
            r = json.loads(f2.readline())
            if "return" in r or "error" in r: return r
    f2.readline(); cmd2("qmp_capabilities")
    def blog():
        return open("/tmp/i2serial.log", errors="ignore").read() if os.path.exists("/tmp/i2serial.log") else ""
    for _ in range(900):
        if "crypto self-test" in blog() or "tkboot: " in blog() and "not found" in blog(): break
        time.sleep(0.1)
    time.sleep(2)
    cmd2("screendump", filename="/tmp/95-installed-boot.ppm"); time.sleep(0.5)
    subprocess.run(["convert", "/tmp/95-installed-boot.ppm", "shots/95-installed-boot.png"])
    q2.terminate(); time.sleep(1)
    boot = blog()
    print(boot[-2500:])
    booted = ("tkboot: started" in boot and "tkboot: jumping to the kernel" in boot
              and "crypto self-test: ALL PASS" in boot and "disk: loaded files" in boot and "disk: TKFS2 partition" in boot)
    print("Booted from the installed disk:", booted)
else:
    print("Booted from the installed disk:", False)

ok = (win_before == win_after and src_before == src_after and "install: refused" in text
      and "install: done" in text and gpt_ok and fat_ok and files_ok and tk_ok and booted)
print("INSTALLER OK:" if ok else "INSTALLER FAILED:", ok)
sys.exit(0 if ok else 1)
