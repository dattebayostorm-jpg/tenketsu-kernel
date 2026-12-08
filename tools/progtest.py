# Program-file test: puts real program files on a FAT32 disk (like a USB stick) and runs them from Tenketsu's terminal:
#   cprog      - a normal glibc C program (gcc -m32 -static -pthread): printf, floats, malloc/mmap, files, folders,
#                opendir, time, sleep, pthreads, thread-local storage. It scores itself.
#   hello, files, threads - Tenketsu SDK examples (sdk/)
#   bench.exe  - a Windows program built with MinGW
# Usage: python3 tools/progtest.py tenketsu-kernel.iso progs/
import json, os, socket, subprocess, sys, time
iso, pdir = sys.argv[1], sys.argv[2]
for f in ("/tmp/p.sock", "/tmp/pserial.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/pdisk.img", "bs=1M", "count=16"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/pfat.img", "bs=1M", "count=64"], capture_output=True)
subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-n", "PROGS", "/tmp/pfat.img"], capture_output=True)
for name in sorted(os.listdir(pdir)):
    subprocess.run(["mcopy", "-i", "/tmp/pfat.img", os.path.join(pdir, name), "::/" + name], check=False)
print(subprocess.run(["mdir", "-i", "/tmp/pfat.img", "::/"], capture_output=True, text=True).stdout)
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/pdisk.img,format=raw,if=ide,index=0",
    "-drive", "file=/tmp/pfat.img,format=raw,if=ide,index=1", "-boot", "d",
    "-m", "512", "-vga", "std", "-display", "none", "-serial", "file:/tmp/pserial.log", "-rtc", "base=localtime",
    "-nic", "user,model=rtl8139", "-qmp", "unix:/tmp/p.sock,server,nowait"])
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
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
SHIFT = {"&": "7", ":": "semicolon", "?": "slash", "_": "minus", "|": "backslash", ">": "dot"}
def combo(mod, k): key(mod, True); time.sleep(0.04); tap(k); key(mod, False); time.sleep(0.08)
def typ(t):
    for ch in t:
        if ch in SHIFT: combo("shift", SHIFT[ch])
        elif ch == "=": tap("equal")
        else: tap(QC.get(ch, ch))
def shot(n): cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
def wait_for(text, secs):
    for _ in range(int(secs * 10)):
        if text in log(): return True
        time.sleep(0.1)
    return False
tap("ret"); time.sleep(1.5)
tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
typ("clear\n"); time.sleep(0.5)
typ("/usb/cprog hello 42\n"); wait_for("GLIBC TEST", 40); time.sleep(1.5)
shot("95-glibc-program")
typ("clear\n"); time.sleep(0.5)
typ("/usb/hello one two\n"); wait_for("SDK HELLO", 10); time.sleep(1)
typ("/usb/files\n"); wait_for("SDK FILES", 10); time.sleep(1)
typ("/usb/threads\n"); wait_for("SDK THREADS", 20); time.sleep(1)
shot("96-sdk-programs")
# SDK 0.2: a program opens a real desktop window, animates it, and gets a key press from the window
typ("/usb/balls &\n"); wait_for("SDK GFX OK", 25); time.sleep(1.5)
shot("96b-sdk-window")
tap("q"); wait_for("SDK GFX BYE", 10); time.sleep(1)
typ("/usb/sketch &\n"); time.sleep(3)
shot("96c-sdk-sketch")
tap("s"); wait_for("SDK SKETCH SAVED", 10); time.sleep(1)
combo("alt", "f4"); time.sleep(1.5)                                  # close the sketch window -> the program gets TK_EV_CLOSE
# SDK 1.0: every example
typ("clear\n"); time.sleep(0.5)
typ("/usb/selftest\n"); wait_for("SDK SELFTEST", 60); time.sleep(1)
shot("96d-sdk-selftest")
typ("clear\n"); time.sleep(0.5)
typ("/usb/procs\n"); wait_for("SDK PROCS OK", 30); time.sleep(1)
shot("96e-sdk-procs")
typ("/usb/uidemo &\n"); wait_for("SDK UIDEMO OK", 20); time.sleep(1.5)
shot("96f-sdk-uidemo")
combo("alt", "f4"); time.sleep(1.5)
typ("/usb/imageview &\n"); wait_for("SDK IMAGE OK", 20); time.sleep(1.5)
shot("96g-sdk-imageview")
combo("alt", "f4"); time.sleep(1.5)
typ("/usb/sysmon &\n"); wait_for("SDK SYSMON OK", 20); time.sleep(1)
shot("96h-sdk-sysmon")
combo("alt", "f4"); time.sleep(1.5)
typ("/usb/piano &\n"); time.sleep(2.5)
shot("96i-sdk-piano")
combo("alt", "f4"); time.sleep(1.5)
typ("clear\n"); time.sleep(0.5)
typ("/usb/fetch http://example.com\n"); wait_for("SDK FETCH", 60); time.sleep(1)
shot("96j-sdk-fetch")
typ("clear\n"); time.sleep(0.5)
typ("/usb/sockhttp\n"); wait_for("SOCK HTTP", 90); time.sleep(1)
shot("96k-socket-http")
typ("clear\n"); time.sleep(0.5)
typ("/usb/gaistatic\n"); wait_for("GAI-OK", 40); time.sleep(1)
typ("clear\n"); time.sleep(0.5)
typ("/usb/bench.exe\n"); time.sleep(8)
shot("97-exe-from-usb")
typ("clear\n"); time.sleep(0.5)
typ("ls /usb\n"); time.sleep(1); typ("linux\n"); time.sleep(1)
shot("98-program-files")
typ("clear\n"); time.sleep(0.5)
typ("/usb/usbwrite\n"); wait_for("USB WRITE TEST", 90); time.sleep(1)
q.terminate(); time.sleep(2)
L = log()
keep = [l for l in L.splitlines() if l.startswith(("  [", "  argv", "  sqrt", "  notes", "  /usb", "  time()", "  4 threads", "GLIBC", "Hello from", "SDK", "  wrote", "  read back",
        "  argument", "run:", "SDK GFX", "SDK SKETCH", "SDK ", "  PASS", "  FAIL", "USB WRITE", "  now:", "  system:", "child ", "worker", "the worker", "got ", "page title", "linux: unknown", "user program crashed", "task:", "SOCK", "sock:", "net:", "GAI", "dns:"))]
print("\n".join(keep))
glibc = "GLIBC TEST PASSED" in L
print("glibc C program passed every check:", glibc)
print("SDK 0.2 window program (frames + key event):", "SDK GFX OK" in L and "SDK GFX KEY q" in L)
import re
m = re.search(r"SDK SELFTEST (PASSED|FAILED) (\d+)/(\d+)", L)
print("SDK 1.0 selftest:", m.group(0) if m else "did not finish")
for name, mark in (("procs (fork/exec/pipe/signal)", "SDK PROCS OK"), ("uidemo window", "SDK UIDEMO OK"), ("imageview (BMP save+load)", "SDK IMAGE OK"),
                   ("sysmon (system info)", "SDK SYSMON OK"), ("fetch (internet)", "SDK FETCH OK")):
    print("SDK 1.0", name + ":", mark in L)
print("glibc sockets (UDP DNS + TCP GET example.com:80):", "SOCK HTTP HTTP/" in L)
print("glibc getaddrinfo (static):", "GAI-OK" in L)
print("SDK 0.2 sketch saved a file:", "SDK SKETCH SAVED" in L)
print("Tenketsu SDK programs OK:", all(x in L for x in ("SDK HELLO OK", "SDK FILES OK", "SDK THREADS OK")))
exe_started = "run: started /usb/bench.exe" in L
crashed = "user program crashed" in L.split("run: started /usb/bench.exe")[-1] if exe_started else True
print("Windows .exe from the USB disk ran:", exe_started and not crashed)
print("USB write test:", "USB WRITE TEST PASSED" in L)
fs = subprocess.run(["fsck.fat", "-n", "/tmp/pfat.img"], capture_output=True, text=True)
print(fs.stdout, end="" if fs.stdout.endswith("\n") or not fs.stdout else "\n")
if fs.stderr: print(fs.stderr, end="" if fs.stderr.endswith("\n") else "\n")
mt = subprocess.run(["mtype", "-i", "/tmp/pfat.img", "::/renamed.txt"], capture_output=True, text=True)
print(mt.stdout, end="" if mt.stdout.endswith("\n") or not mt.stdout else "\n")
if mt.stderr: print(mt.stderr, end="" if mt.stderr.endswith("\n") else "\n")
md = subprocess.run(["mdir", "-i", "/tmp/pfat.img", "::/newdir"], capture_output=True, text=True)
print(md.stdout, end="" if md.stdout.endswith("\n") or not md.stdout else "\n")
if md.stderr: print(md.stderr, end="" if md.stderr.endswith("\n") else "\n")
