# Intel Ethernet test: boots Tenketsu twice with only an Intel card - e1000 (82540EM) and e1000e (82574L) -
# then looks up a real host name over the internet from the terminal (DHCP + DNS = sending AND receiving work).
import json, os, socket, subprocess, sys, time
iso = sys.argv[1]
QC = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash", ".": "dot"}
def run(model, shotname):
    for f in ("/tmp/e.sock", "/tmp/eserial.log"):
        if os.path.exists(f): os.remove(f)
    subprocess.run(["dd", "if=/dev/zero", "of=/tmp/edisk.img", "bs=1M", "count=16"], capture_output=True)
    q = subprocess.Popen(["qemu-system-x86_64", "-cdrom", iso, "-drive", "file=/tmp/edisk.img,format=raw,if=ide,index=0", "-boot", "d",
        "-m", "256", "-vga", "std", "-display", "none", "-serial", "file:/tmp/eserial.log", "-rtc", "base=localtime",
        "-nic", "user,model=" + model, "-qmp", "unix:/tmp/e.sock,server,nowait"])
    for _ in range(100):
        if os.path.exists("/tmp/e.sock"): break
        time.sleep(0.1)
    s = socket.socket(socket.AF_UNIX); s.connect("/tmp/e.sock"); f = s.makefile("rw")
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a} if a else {"execute": c}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    f.readline(); cmd("qmp_capabilities")
    for _ in range(900):
        if os.path.exists("/tmp/eserial.log") and "crypto self-test" in open("/tmp/eserial.log", errors="ignore").read(): break
        time.sleep(0.1)
    time.sleep(4)
    def key(k, down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
    def tap(k): key(k, True); time.sleep(0.05); key(k, False); time.sleep(0.08)
    def typ(t):
        for ch in t: tap(QC.get(ch, ch))
    tap("ret"); time.sleep(1.5)
    tap("meta_l"); time.sleep(1); typ("terminal"); tap("ret"); time.sleep(1.5)
    typ("host example.com\n"); time.sleep(8)
    cmd("screendump", filename="/tmp/" + shotname + ".ppm"); time.sleep(0.6)
    subprocess.run(["convert", "/tmp/" + shotname + ".ppm", "shots/" + shotname + ".png"])
    q.terminate(); time.sleep(1)
    log = open("/tmp/eserial.log", errors="ignore").read()
    lines = [l for l in log.splitlines() if l.startswith("net:")]
    print(model + ":", lines)
    print(model + " DHCP over Intel card:", any("Intel" in l and "from DHCP" in l for l in lines))
run("e1000", "85-intel-e1000")
run("e1000e", "86-intel-e1000e")
