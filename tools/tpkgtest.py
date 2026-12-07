# Package manager test. Boots Tenketsu with a blank disk and BusyBox on a FAT stick,
# runs `tpkg install hello` (Debian bookworm i386, dynamic GNU hello), then runs hello.
# The program must print "Hello, world!". A SHA256 mismatch is a failure.
# Usage: python3 tools/tpkgtest.py tenketsu-kernel.iso build/bb/busybox
import json, os, socket, subprocess, sys, time
iso, busybox = sys.argv[1], sys.argv[2]
if not os.path.isfile(busybox):
    print("busybox is missing:", busybox); sys.exit(1)
for f in ("/tmp/p.sock", "/tmp/pserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/pdisk.img", "bs=1M", "count=256"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/pfat.img", "bs=1M", "count=32"], capture_output=True)
subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-n", "TPKG", "/tmp/pfat.img"], check=True)
subprocess.run(["mcopy", "-i", "/tmp/pfat.img", busybox, "::/busybox"], check=True)
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso,
    "-drive", "file=/tmp/pdisk.img,format=raw,if=ide,index=0",
    "-drive", "file=/tmp/pfat.img,format=raw,if=ide,index=1", "-boot", "d",
    "-m", "512", "-vga", "std", "-display", "none", "-serial", "file:/tmp/pserial.log",
    "-rtc", "base=localtime", "-nic", "user,model=rtl8139",
    "-qmp", "unix:/tmp/p.sock,server,nowait"])
res = {}
try:
    for _ in range(100):
        if os.path.exists("/tmp/p.sock"): break
        time.sleep(0.1)
    s = socket.socket(socket.AF_UNIX); s.connect("/tmp/p.sock"); f = s.makefile("rw")
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    f.readline(); cmd("qmp_capabilities")
    def log(): return open("/tmp/pserial.log", errors="ignore").read() if os.path.exists("/tmp/pserial.log") else ""
    for _ in range(900):
        if "crypto self-test" in log(): break
        time.sleep(0.1)
    time.sleep(4)
    PLAIN = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
    def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
    def tap(k): key(k, True); time.sleep(0.04); key(k, False); time.sleep(0.07)
    def typ(t):
        for ch in t:
            if ch.isupper():
                key("shift", True); time.sleep(0.04); tap(ch.lower()); key("shift", False); time.sleep(0.07)
            else: tap(PLAIN.get(ch, ch))
    def wait_for(text, secs):
        last = ""
        for i in range(int(secs * 10)):
            L = log()
            if text in L: return True
            if i % 300 == 299:
                lines = [ln for ln in L.splitlines() if any(x in ln for x in ("tpkg", "TPKG", "SHA256", "wget", "linux:", "error"))]
                tip = lines[-1] if lines else "(no tpkg output yet)"
                if tip != last:
                    print(" ...", tip, flush=True); last = tip
            time.sleep(0.1)
        return False
    os.makedirs("shots", exist_ok=True)
    tap("ret"); time.sleep(1.5)
    tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
    typ("/usb/busybox sh /bin/tpkg install hello\n")
    res["install hello"] = wait_for("TPKG-INSTALLED hello", 2700)
    print(("PASS " if res["install hello"] else "FAIL ") + "install hello", flush=True)
    if "SHA256 mismatch" in log():
        res["sha256"] = False
        print("FAIL sha256", flush=True)
    else:
        res["sha256"] = True
        print("PASS sha256", flush=True)
    time.sleep(1)
    typ("/usr/bin/hello\n")
    res["hello"] = wait_for("Hello, world!", 90)
    print(("PASS " if res["hello"] else "FAIL ") + "hello", flush=True)
finally:
    if q.poll() is None: q.terminate()
    time.sleep(2)
L = open("/tmp/pserial.log", errors="ignore").read() if os.path.exists("/tmp/pserial.log") else ""
keep = [ln for ln in L.splitlines() if any(x in ln for x in ("tpkg", "TPKG", "Hello", "SHA256", "linux:", "crashed", "unknown system", "wget", "sock:", "error"))]
print("\n".join(keep[-160:]))
unknown = sorted(set(ln.split("call ")[-1] for ln in L.splitlines() if "linux: unknown system call" in ln))
print("system calls tpkg or hello asked for that Tenketsu doesn't have yet:", unknown)
n = sum(1 for k in res if res[k])
print("TPKG TEST: %d/%d passed" % (n, len(res)))
sys.exit(0 if res.get("install hello") and res.get("hello") and res.get("sha256") else 1)
