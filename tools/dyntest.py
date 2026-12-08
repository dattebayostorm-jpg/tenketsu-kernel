# Dynamic linking test. Builds nothing itself: the workflow compiles dynhello / dynmath / dynthread
# with gcc -m32 (no -static) and passes them here, plus the static BusyBox that copies libraries onto
# Tenketsu's own disk. Shared libraries are taken from the runner (ldd) and stored on the FAT disk
# under /tree with their real paths, so the script can place /lib/ld-linux.so.2 and friends at the
# paths the dynamic linker searches.
# Usage: python3 tools/dyntest.py tenketsu-kernel.iso dynroot/ build/bb/busybox
import json, os, re, socket, subprocess, sys, time
iso, pdir, busybox = sys.argv[1], sys.argv[2], sys.argv[3]
bins = ["dynhello", "dynmath", "dynthread"]
if not os.path.isfile(busybox):
    print("busybox is missing:", busybox); sys.exit(1)
for name in bins + ["gaidyn"]:
    if not os.path.isfile(os.path.join(pdir, name)):
        print("missing program:", name); sys.exit(1)

def so_paths(binary):
    paths = []
    out = subprocess.check_output(["ldd", binary], text=True, stderr=subprocess.STDOUT)
    print("--- ldd", os.path.basename(binary))
    print(out.rstrip())
    hdr = subprocess.check_output(["readelf", "-h", "-l", binary], text=True, stderr=subprocess.STDOUT)
    for line in hdr.splitlines():
        if "Type:" in line or "interpreter:" in line or "Entry point" in line: print(line.strip())
    for line in out.splitlines():
        line = line.strip()
        if "=>" in line:
            bits = line.split()
            if len(bits) >= 3 and bits[2].startswith("/"): paths.append(bits[2])
        elif line.startswith("/"):
            paths.append(line.split()[0])
    m = re.search(r"interpreter:\s*(\S+)", hdr)
    if m: paths.append(m.group(1).rstrip("]"))
    return paths

wanted = {}
for name in bins + ["gaidyn"]:
    for p in so_paths(os.path.join(pdir, name)):
        real = os.path.realpath(p)
        if os.path.isfile(real):
            wanted[p] = real
            if os.path.normpath(real) != os.path.normpath(p): wanted[real] = real
        else:
            print("not a file, skipped:", p)
if not any("ld-linux" in p for p in wanted):
    print("ld.so was not found"); sys.exit(1)
print("libraries to install:", ", ".join(sorted(wanted)))

for f in ("/tmp/d.sock", "/tmp/dserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/ddisk.img", "bs=1M", "count=32"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/dfat.img", "bs=1M", "count=64"], capture_output=True)
subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-n", "DYN", "/tmp/dfat.img"], check=True)
def place(local, fat_path):
    cur = ""
    for part in fat_path.strip("/").split("/")[:-1]:
        cur += "/" + part
        subprocess.run(["mmd", "-i", "/tmp/dfat.img", "::" + cur], capture_output=True)
    r = subprocess.run(["mcopy", "-o", "-i", "/tmp/dfat.img", local, "::" + fat_path], capture_output=True, text=True)
    if r.returncode != 0:
        print("mcopy failed", local, fat_path, r.stderr); sys.exit(1)
place(busybox, "/busybox")
for name in bins + ["gaidyn"]: place(os.path.join(pdir, name), "/" + name)
script = ["#!/bin/sh"]
for parent in sorted(set(os.path.dirname(p) for p in wanted)):
    script.append("mkdir -p " + parent)
for dest, src in sorted(wanted.items()):
    place(src, "/tree" + dest)
    script.append("cp /usb/tree" + dest + " " + dest)
script.append("echo DYN-LIBS-OK")
open("/tmp/dynsetup.sh", "w", newline="\n").write("\n".join(script) + "\n")
print("--- dynsetup.sh")
print("\n".join(script))
place("/tmp/dynsetup.sh", "/dynsetup.sh")

res = {}
gai_ok = False
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/ddisk.img,format=raw,if=ide,index=0",
    "-drive", "file=/tmp/dfat.img,format=raw,if=ide,index=1", "-boot", "d",
    "-m", "512", "-vga", "std", "-display", "none", "-serial", "file:/tmp/dserial.log", "-rtc", "base=localtime",
    "-nic", "user,model=rtl8139", "-qmp", "unix:/tmp/d.sock,server,nowait"])
try:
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
    for _ in range(900):
        if "crypto self-test" in log(): break
        time.sleep(0.1)
    time.sleep(4)
    PLAIN = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot", ",": "comma", ";": "semicolon", "=": "equal"}
    SHIFT = {"_": "minus"}
    def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
    def tap(k): key(k, True); time.sleep(0.04); key(k, False); time.sleep(0.07)
    def combo(mod, k): key(mod, True); time.sleep(0.04); tap(k); key(mod, False); time.sleep(0.07)
    def typ(t):
        for ch in t:
            if ch in SHIFT: combo("shift", SHIFT[ch])
            elif ch.isupper(): combo("shift", ch.lower())
            else: tap(PLAIN.get(ch, ch))
    def wait_for(text, secs):
        for _ in range(int(secs * 10)):
            if text in log(): return True
            time.sleep(0.1)
        return False
    os.makedirs("shots", exist_ok=True)
    tap("ret"); time.sleep(1.5)
    tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
    typ("/usb/busybox sh /usb/dynsetup.sh\n")
    res["copy libs"] = wait_for("DYN-LIBS-OK", 180); print(("PASS " if res["copy libs"] else "FAIL ") + "copy libs", flush=True)
    time.sleep(0.8)
    for name, marker, secs in (("dynhello", "DYN-HELLO-OK", 40), ("dynmath", "DYN-MATH-OK", 40), ("dynthread", "DYN-THREAD-OK", 40)):
        typ("/usb/" + name + "\n")
        res[name] = wait_for(marker, secs); print(("PASS " if res[name] else "FAIL ") + name, flush=True)
        time.sleep(0.5)
    typ("/usb/gaidyn\n")
    gai_ok = wait_for("GAI-OK", 40); print(("PASS " if gai_ok else "FAIL ") + "getaddrinfo", flush=True)
    q.terminate(); time.sleep(2)
finally:
    if q.poll() is None: q.terminate()
L = open("/tmp/dserial.log", errors="ignore").read() if os.path.exists("/tmp/dserial.log") else ""
keep = [l for l in L.splitlines() if any(x in l for x in ("DYN-", "linux:", "crashed", "interpreter", "error", "ld.so", "unknown system", "GAI", "dns:", "sock:"))]
print("\n".join(keep[-120:]))
unknown = sorted(set(l.split("call ")[-1] for l in L.splitlines() if "linux: unknown system call" in l))
print("system calls the dynamic programs asked for that Tenketsu doesn't have yet:", unknown)
n = sum(1 for k in res if res[k])
print("DYNAMIC LINK TEST: %d/%d passed" % (n, len(res)))
print("dynamic getaddrinfo:", "PASS" if gai_ok else "FAIL")
sys.exit(0 if n == len(res) and gai_ok else 1)
