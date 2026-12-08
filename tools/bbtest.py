# Unix processes test: runs the real BusyBox shell (ash) on Tenketsu from a FAT32 disk and types commands into it.
# Each command prints a marker only if the feature really works (typed text never reaches the serial log;
# only program output does). Checks fork, execve, wait4, pipes (incl. > 4 KB and SIGPIPE), exit codes,
# redirection to Tenketsu's own disk, background jobs + wait (SIGCHLD), keyboard input to a program (cat + Ctrl+D)
# and Ctrl+C (SIGINT kills the child, the shell survives).
# Usage: python3 tools/bbtest.py tenketsu-kernel.iso dir_with_busybox/
import json, os, socket, subprocess, sys, time
iso, pdir = sys.argv[1], sys.argv[2]
for f in ("/tmp/b.sock", "/tmp/bserial2.log"):
    if os.path.exists(f): os.remove(f)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/bdisk.img", "bs=1M", "count=16"], capture_output=True)
subprocess.run(["dd", "if=/dev/zero", "of=/tmp/bfat.img", "bs=1M", "count=64"], capture_output=True)
subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-n", "BUSYBOX", "/tmp/bfat.img"], capture_output=True)
for name in sorted(os.listdir(pdir)):
    subprocess.run(["mcopy", "-i", "/tmp/bfat.img", os.path.join(pdir, name), "::/" + name], check=False)
print(subprocess.run(["mdir", "-i", "/tmp/bfat.img", "::/"], capture_output=True, text=True).stdout)
q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/bdisk.img,format=raw,if=ide,index=0",
    "-drive", "file=/tmp/bfat.img,format=raw,if=ide,index=1", "-boot", "d",
    "-m", "512", "-vga", "std", "-display", "none", "-serial", "file:/tmp/bserial2.log", "-rtc", "base=localtime",
    "-nic", "user,model=rtl8139", "-qmp", "unix:/tmp/b.sock,server,nowait"])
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
def log(): return open("/tmp/bserial2.log", errors="ignore").read() if os.path.exists("/tmp/bserial2.log") else ""
for _ in range(900):
    if "crypto self-test" in log(): break
    time.sleep(0.1)
time.sleep(4)
PLAIN = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot", ",": "comma", ";": "semicolon", "=": "equal",
         "'": "apostrophe", "`": "grave_accent", "[": "bracket_left", "]": "bracket_right", "\\": "backslash"}
SHIFT = {"|": "backslash", ">": "dot", "<": "comma", "$": "4", "&": "7", "*": "8", "(": "9", ")": "0", "_": "minus", "+": "equal",
         '"': "apostrophe", ":": "semicolon", "!": "1", "?": "slash", "#": "3", "{": "bracket_left", "}": "bracket_right", "~": "grave_accent",
         "@": "2", "%": "5", "^": "6"}
def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
def tap(k): key(k, True); time.sleep(0.04); key(k, False); time.sleep(0.07)
def combo(mod, k): key(mod, True); time.sleep(0.04); tap(k); key(mod, False); time.sleep(0.07)
def typ(t):
    for ch in t:
        if ch in SHIFT: combo("shift", SHIFT[ch])
        elif ch.isupper(): combo("shift", ch.lower())
        else: tap(PLAIN.get(ch, ch))
def shot(n): cmd("screendump", filename="/tmp/" + n + ".ppm"); time.sleep(0.6); subprocess.run(["convert", "/tmp/" + n + ".ppm", "shots/" + n + ".png"])
def wait_for(text, secs):
    for _ in range(int(secs * 10)):
        if text in log(): return True
        time.sleep(0.1)
    return False
os.makedirs("shots", exist_ok=True)
tap("ret"); time.sleep(1.5)
tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
typ("clear\n"); time.sleep(0.5)
typ("/usb/busybox sh\n"); time.sleep(4)
TESTS = [
    ("echo", "echo BB-ECHO-OK\n", "BB-ECHO-OK", 8),
    ("pipe", "echo one two three | wc -w | sed s/3/BB-PIPE-OK/\n", "BB-PIPE-OK", 15),
    ("ls + grep", "ls /usb | grep busybox | sed s/busybox/BB-LS-OK/\n", "BB-LS-OK", 15),
    ("for loop", "for i in 1 2 3; do echo n$i; done | tr -d '\\n'; echo\n", "n1n2n3", 15),
    ("exit code", "sh -c 'exit 7'; echo BB-EXIT-$?\n", "BB-EXIT-7", 15),
    ("file redirect", "echo saved > /home/bb.txt; cat /home/bb.txt | sed s/saved/BB-FILE-OK/\n", "BB-FILE-OK", 15),
    ("execve", "/usb/busybox echo BB-EXEC-OK\n", "BB-EXEC-OK", 15),
    ("env", "env | grep -c PATH= | sed s/1/BB-ENV-OK/\n", "BB-ENV-OK", 15),
    ("big pipe", "seq 1 3000 | sort -rn | head -n 1 | sed s/3000/BB-BIGPIPE-OK/\n", "BB-BIGPIPE-OK", 40),
    ("SIGPIPE", "yes | head -n 3 | wc -l | sed s/3/BB-SIGPIPE-OK/\n", "BB-SIGPIPE-OK", 30),
    ("background + wait", "sleep 1 & wait; echo BB-WAIT-OK\n", "BB-WAIT-OK", 20),
]
res = {}
for name, line, marker, secs in TESTS:
    typ(line); ok = wait_for(marker, secs); res[name] = ok; print(("PASS " if ok else "FAIL ") + name, flush=True)
shot("99a-busybox-shell")
# keyboard input to a program: cat echoes what we type, Ctrl+D ends it
typ("cat\n"); time.sleep(1.5); typ("tty-input-works\n"); time.sleep(1); combo("ctrl", "d"); time.sleep(1)
res["keyboard -> cat"] = wait_for("tty-input-works", 10); print(("PASS " if res["keyboard -> cat"] else "FAIL ") + "keyboard -> cat")
typ("echo BB-AFTER-CAT\n"); res["Ctrl+D ends cat"] = wait_for("BB-AFTER-CAT", 10); print(("PASS " if res["Ctrl+D ends cat"] else "FAIL ") + "Ctrl+D ends cat")
# Ctrl+C: SIGINT stops sleep, the shell lives on
typ("sleep 30\n"); time.sleep(2.5); combo("ctrl", "c"); time.sleep(1.5)
typ("echo BB-INT-OK\n"); res["Ctrl+C"] = wait_for("BB-INT-OK", 10); print(("PASS " if res["Ctrl+C"] else "FAIL ") + "Ctrl+C")
typ("busybox | head -n 1\n"); time.sleep(3)
shot("99b-busybox-input-signals")
def fresh(since, text, secs):
    for _ in range(int(secs * 10)):
        if text in log()[since:]: return True
        time.sleep(0.1)
    return False
# /etc/hosts must stay localhost only. Names come from the DHCP nameserver.
since = len(log())
typ("cat /etc/hosts\n")
res["hosts"] = fresh(since, "127.0.0.1 localhost", 15)
hosts_out = log()[since:]
if "example.com" in hosts_out or "deb.debian.org" in hosts_out: res["hosts"] = False
print(("PASS " if res["hosts"] else "FAIL ") + "hosts", flush=True)
if not res["hosts"]: print("hosts output:", hosts_out[-400:], flush=True)
since = len(log())
typ("cat /etc/resolv.conf\n")
res["resolv.conf"] = fresh(since, "nameserver", 15)
print(("PASS " if res["resolv.conf"] else "FAIL ") + "resolv.conf", flush=True)
if not res["resolv.conf"]: print("resolv output:", log()[since:][-400:], flush=True)
typ("/usb/busybox nslookup example.com; echo NSLOOKUP-DONE\n")
saw_name = wait_for("Name:\texample.com", 30)
saw_done = wait_for("NSLOOKUP-DONE", 20)
res["nslookup"] = saw_name and saw_done
print(("PASS " if res["nslookup"] else "FAIL ") + "nslookup", flush=True)
typ("/usb/gaistatic\n")
res["getaddrinfo"] = wait_for("GAI-OK", 40)
print(("PASS " if res["getaddrinfo"] else "FAIL ") + "getaddrinfo", flush=True)
typ("/usb/busybox wget -O - http://example.com\n")
res["wget"] = wait_for("Example Domain", 90)
print(("PASS " if res["wget"] else "FAIL ") + "wget", flush=True)
shot("99c-busybox-wget")
typ("exit\n"); time.sleep(3)
typ("procs\n"); time.sleep(1)
q.terminate(); time.sleep(2)
L = log()
keep = [l for l in L.splitlines() if any(x in l for x in ("BB-", "n1n2n3", "tty-input", "BusyBox v", "linux: unknown", "crashed", "signal:", "exec:", "task:", "Example Domain", "wget", "sock:", "bad address", "Name:", "nameserver", "GAI", "localhost", "timed out", "Can't find"))]
print("\n".join(keep[-80:]))
unknown = sorted(set(l.split("call ")[-1] for l in L.splitlines() if "linux: unknown system call" in l))
print("system calls BusyBox asked for that Tenketsu doesn't have yet:", unknown)
n = sum(res.values())
print(f"BUSYBOX UNIX TEST: {n}/{len(res)} passed")
sys.exit(0 if n == len(res) else 1)
