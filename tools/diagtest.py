# Boot-log test: a FAT32 "boot stick" that holds tenketsu/kernel.elf is attached; the kernel must save
# tenketsu/bootlog.txt on it (boot report + PCI list), and `hwinfo` / `savelog` must work in the terminal.
# A second run with a stick WITHOUT tenketsu/kernel.elf checks that nothing is ever written there.
# Usage: python3 tools/diagtest.py tenketsu-kernel.iso
import json, os, socket, subprocess, sys, time
iso = sys.argv[1]
def make_stick(path, ours):
    subprocess.run(["dd", "if=/dev/zero", "of=" + path, "bs=1M", "count=64"], capture_output=True)
    subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-n", "TKSTICK", path], capture_output=True)
    open("/tmp/readme.txt", "w").write("user file - must stay untouched\n")
    subprocess.run(["mcopy", "-i", path, "/tmp/readme.txt", "::/readme.txt"])
    if ours:
        subprocess.run(["mmd", "-i", path, "::/tenketsu"])
        src = "build/kernel.elf" if os.path.exists("build/kernel.elf") else "/tmp/readme.txt"
        subprocess.run(["mcopy", "-i", path, src, "::/tenketsu/kernel.elf"])
def boot(stick, tag, interact):
    for f in ("/tmp/d.sock", "/tmp/dserial.log"):
        if os.path.exists(f): os.remove(f)
    subprocess.run(["dd", "if=/dev/zero", "of=/tmp/ddisk.img", "bs=1M", "count=16"], capture_output=True)
    q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/ddisk.img,format=raw,if=ide,index=0",
        "-drive", "file=" + stick + ",format=raw,if=ide,index=1", "-boot", "d", "-m", "512", "-vga", "std", "-display", "none",
        "-serial", "file:/tmp/dserial.log", "-rtc", "base=localtime", "-qmp", "unix:/tmp/d.sock,server,nowait"])
    for _ in range(100):
        if os.path.exists("/tmp/d.sock"): break
        time.sleep(0.1)
    s = socket.socket(socket.AF_UNIX); s.connect("/tmp/d.sock"); f = s.makefile("rw")
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    f.readline(); cmd("qmp_capabilities")
    def log(): return open("/tmp/dserial.log", errors="ignore").read() if os.path.exists("/tmp/dserial.log") else ""
    def wait_for(t, secs):
        for _ in range(int(secs * 10)):
            if t in log(): return True
            time.sleep(0.1)
        return False
    ok = wait_for("bootlog: ", 120)
    if interact:
        time.sleep(3)
        def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
        def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
        def typ(t):
            for ch in t: tap({" ": "spc", "\n": "ret"}.get(ch, ch))
        tap("ret"); time.sleep(1.5)
        tap("meta_l"); time.sleep(1); typ("terminal\n"); time.sleep(1.5)
        typ("clear\n"); time.sleep(0.4); typ("hwinfo\n"); time.sleep(1.5)
        cmd("screendump", filename="/tmp/hw.ppm"); time.sleep(0.6); os.makedirs("shots", exist_ok=True)
        subprocess.run(["convert", "/tmp/hw.ppm", "shots/96-hwinfo.png"])
        typ("savelog\n"); time.sleep(3)
    q.kill(); q.wait()
    return ok, log()
fails = []
make_stick("/tmp/stick.img", True)
ok, serial = boot("/tmp/stick.img", "ours", True)
print("serial bootlog line:", [l for l in serial.splitlines() if l.startswith("bootlog:")])
r = subprocess.run(["mtype", "-i", "/tmp/stick.img", "::/tenketsu/bootlog.txt"], capture_output=True, text=True, errors="ignore")
blog = r.stdout
print("---- bootlog.txt (first 60 lines) ----"); print("\n".join(blog.splitlines()[:60]))
if "Tenketsu boot report" not in blog: fails.append("bootlog.txt missing or has no boot report")
if "pci 00:" not in blog: fails.append("no PCI list in bootlog.txt")
if "signed in" not in blog: fails.append("log not re-saved after sign-in/savelog")
if subprocess.run(["mtype", "-i", "/tmp/stick.img", "::/readme.txt"], capture_output=True, text=True).stdout != "user file - must stay untouched\n": fails.append("user file changed")
fs = subprocess.run(["fsck.fat", "-n", "/tmp/stick.img"], capture_output=True, text=True); print(fs.stdout[-400:])
if fs.returncode not in (0, 1): fails.append("fsck.fat reports errors")
make_stick("/tmp/other.img", False)
ok2, serial2 = boot("/tmp/other.img", "other", False)
listing = subprocess.run(["mdir", "-i", "/tmp/other.img", "-b", "::/"], capture_output=True, text=True).stdout
print("other stick:", listing.strip())
if "bootlog" in listing.lower() or "tenketsu" in listing.lower(): fails.append("wrote to a stick that is not a Tenketsu boot stick")
if "bootlog: not saved" not in serial2: fails.append("expected 'not saved' on a foreign stick")
print("DIAG TEST", "PASS" if not fails else "FAIL: " + "; ".join(fails))
sys.exit(1 if fails else 0)
