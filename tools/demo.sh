#!/bin/bash
# Boots Tenketsu OS in QEMU, drives it with the virtual mouse + keyboard, takes screenshots and records a video.
set -u
ISO=${1:-tenketsu-kernel.iso}
mkdir -p shots /tmp/v
dd if=/dev/zero of=/tmp/disk.img bs=1M count=64 2>/dev/null
# a FAT32 "USB stick" made by Linux tools (like Windows would format it), with long names, a folder and a 300 KB file
dd if=/dev/zero of=/tmp/usb.img bs=1M count=64 2>/dev/null; mkfs.vfat -F 32 -n TENKETSU /tmp/usb.img >/dev/null
printf 'Hello from a FAT32 USB stick!\nThis file was made on Linux and read by Tenketsu OS.\n' > "/tmp/Hello from Windows.txt"
python3 -c "open('/tmp/report.txt','w').write(''.join('line %05d: Tenketsu reads FAT32 cluster chains.\n' % i for i in range(6000)))"
mmd -i /tmp/usb.img ::/Photos; mcopy -i /tmp/usb.img "/tmp/Hello from Windows.txt" ::/; mcopy -i /tmp/usb.img /tmp/report.txt ::/report.txt; mcopy -i /tmp/usb.img /tmp/report.txt ::/Photos/holiday-notes.txt
qemu-system-x86_64 -cdrom "$ISO" -drive file=/tmp/disk.img,format=raw,if=ide,index=0 -device qemu-xhci,id=xhci -drive if=none,id=stick,format=raw,file=/tmp/usb.img -device usb-storage,bus=xhci.0,drive=stick -boot d -m 256 -vga std -display none -nic user,model=rtl8139 -serial file:/tmp/serial.log -d guest_errors -D /tmp/qemu.log -rtc base=localtime \
  -qmp unix:/tmp/q.sock,server,nowait -qmp unix:/tmp/r.sock,server,nowait &
QPID=$!
sleep 1.5
for i in $(seq 900); do grep -qE "crypto self-test|PANIC" /tmp/serial.log 2>/dev/null && break; sleep 0.1; done; echo "kernel up after wait loop $i"
# one persistent QMP connection per socket (a new connection per command dropped ~1 in 5 commands)
mkfifo /tmp/qin /tmp/rin
socat - UNIX-CONNECT:/tmp/q.sock < /tmp/qin > /tmp/qout.log &
socat - UNIX-CONNECT:/tmp/r.sock < /tmp/rin > /dev/null &
exec 3>/tmp/qin 4>/tmp/rin
echo '{"execute":"qmp_capabilities"}' >&3; echo '{"execute":"qmp_capabilities"}' >&4
q()  { echo "$1" >&3; }
shot() { rm -f /tmp/$1.ppm; q "{\"execute\":\"screendump\",\"arguments\":{\"filename\":\"/tmp/$1.ppm\"}}"; for i in $(seq 40); do [ -s /tmp/$1.ppm ] && break; sleep 0.1; done; sleep 0.3; convert /tmp/$1.ppm shots/$1.png; echo "shot $1"; }
key() { q "{\"execute\":\"send-key\",\"arguments\":{\"keys\":[{\"type\":\"qcode\",\"data\":\"$1\"}],\"hold-time\":40}}"; sleep 0.13; }
skey() { q "{\"execute\":\"send-key\",\"arguments\":{\"keys\":[{\"type\":\"qcode\",\"data\":\"shift\"},{\"type\":\"qcode\",\"data\":\"$1\"}],\"hold-time\":40}}"; sleep 0.13; }
typ() { echo "$1" | fold -w1 | while IFS= read -r ch; do case "$ch" in " ") key spc;; "*") skey 8;; "'") key apostrophe;; "{") skey bracket_left;; "}") skey bracket_right;; "[") key bracket_left;; "]") key bracket_right;; ",") key comma;; ";") key semicolon;; ":") skey semicolon;; "|") skey backslash;; ">") skey dot;; "<") skey comma;; "$") skey 4;; "=") key equal;; "(") skey 9;; ")") skey 0;; "_") skey minus;; "+") skey equal;; "?") skey slash;; "!") skey 1;; "&") skey 7;; ".") key dot;; "-") key minus;; "/") key slash;; [A-Z]) skey "$(echo "$ch" | tr A-Z a-z)";; "") ;; *) key "$ch";; esac; done; key ret; sleep 0.8; }
CX=512; CY=384
mv() { q "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"rel\",\"data\":{\"axis\":\"x\",\"value\":$1}},{\"type\":\"rel\",\"data\":{\"axis\":\"y\",\"value\":$2}}]}}"; sleep 0.04; }
go() { # glide to an absolute point
  local tx=$1 ty=$2
  while [ $CX -ne $tx ] || [ $CY -ne $ty ]; do
    local dx=$((tx-CX)) dy=$((ty-CY))
    [ $dx -gt 40 ] && dx=40; [ $dx -lt -40 ] && dx=-40; [ $dy -gt 40 ] && dy=40; [ $dy -lt -40 ] && dy=-40
    mv $dx $dy; CX=$((CX+dx)); CY=$((CY+dy))
  done; sleep 0.2; }
btn() { q "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"btn\",\"data\":{\"down\":$1,\"button\":\"left\"}}]}}"; sleep 0.12; }
home() { for i in 1 2 3 4 5 6 7; do mv -200 -200; done; sleep 0.2; CX=0; CY=0; }   # slam into the corner: cancels any drift
click() { home; go $1 $2; btn true; btn false; sleep 0.5; }
rclick() { home; go $1 $2; q "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"btn\",\"data\":{\"down\":true,\"button\":\"right\"}}]}}"; sleep 0.12; q "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"right\"}}]}}"; sleep 0.5; }
combo() { local ks=""; for k in "$@"; do ks="$ks{\"type\":\"qcode\",\"data\":\"$k\"},"; done; q "{\"execute\":\"send-key\",\"arguments\":{\"keys\":[${ks%,}],\"hold-time\":80}}"; sleep 0.4; }
drag() { home; go $1 $2; btn true; go $3 $4; btn false; sleep 0.3; }

# video recorder on the second QMP socket
touch /tmp/rec
( i=0; while [ -f /tmp/rec ]; do i=$((i+1)); echo "{\"execute\":\"screendump\",\"arguments\":{\"filename\":\"/tmp/v/$(printf %05d $i).ppm\"}}" >&4; sleep 0.12; done ) &
RPID=$!
T0=$(date +%s.%N)

sleep 1.0; shot 0-splash
sleep 2.5; shot 1-lock
click 512 600; sleep 1.2; shot 2-desktop                 # unlock (toast slides in)
launch() { key meta_l; sleep 0.5; typ "$1"; sleep 0.8; }  # Windows key opens Start; type + Enter
click 272 744; sleep 0.6; shot 3-start; click 272 744; sleep 0.3; key meta_l; sleep 0.4; key t; sleep 0.6; shot 3b-start-search; key esc; key esc; sleep 0.3
launch terminal; typ sysinfo; typ ls; typ "cat todo.txt"; shot 4-terminal
launch files; sleep 0.5; shot 5-files
launch text; typ "Hello from Tenketsu OS"; typ "Written from scratch."; shot 6-editor
launch calc; typ "12*34"; sleep 0.4; shot 7-calculator
launch paint
home; go 340 230; btn true; go 560 230; btn false; home; go 450 230; btn true; go 450 430; btn false
home; go 640 260; btn true; go 690 300; go 700 360; go 680 420; go 640 440; go 600 420; go 585 360; go 600 300; go 640 260; btn false
sleep 0.4; shot 8-paint
launch clock; sleep 1; shot 9-clock
launch calendar; sleep 0.6; shot 10-calendar
launch store; sleep 0.6; shot 11-store
click 171 252; sleep 2.0; click 386 252; sleep 2.0; click 601 252; sleep 2.0; click 171 372; sleep 2.0; shot 12-store-installed
launch snake; key a; sleep 6; shot 13-snake
launch mines; sleep 0.5; shot 14-mines
launch piano; key a; sleep 0.3; key d; sleep 0.3; shot 15-piano
launch photos; sleep 0.6; shot 16-photos
launch settings; sleep 0.5; click 378 181; sleep 0.3; click 588 301; sleep 0.8; shot 17-settings
launch task; sleep 1.5; shot 18-tasks
launch about; sleep 0.6; shot 19-about
launch terminal; typ clear; typ ifconfig; typ "ping 10.0.2.2"; typ "host example.com"; sleep 5; shot 20-network
key esc; sleep 0.5; launch browser; sleep 1.5; shot 21-browser-home
typ "info.cern.ch"; sleep 4; shot 22-browser-cern
key down; key down; sleep 0.4
key meta_l; sleep 0.4; typ browser; sleep 0.5
typ "india"; sleep 8; shot 23-browser-search
launch store; sleep 0.5; click 386 372; sleep 2; click 601 372; sleep 2; click 171 492; sleep 2; click 386 492; sleep 2; click 601 492; sleep 2; click 171 612; sleep 2.2; shot 24-store-all
launch 2048; key left; key up; key right; key down; key left; sleep 0.5; shot 25-2048
launch tic; sleep 0.5; shot 26-tictactoe
launch "to do"; typ "Show Tenketsu OS at school"; typ "Finish SWE-bench v3"; shot 27-todo
launch sheets; typ 120; typ 80; typ "=SUM(A1:A2)"; sleep 0.4; shot 28-sheets
launch assistant; typ "what is 12 * 34"; typ "who made you"; sleep 0.5; shot 29-assistant
launch solitaire; sleep 0.5; shot 30-solitaire
launch chess; sleep 0.5; shot 31-chess
launch sudoku; sleep 0.5; shot 32-sudoku
launch docs; typ "My first Tenketsu document"; sleep 0.4; shot 33-docs
launch slides; sleep 0.5; shot 34-slides
click 381 144; sleep 1; shot 35-present; key esc; sleep 0.3
launch music; sleep 0.5; shot 36-music
launch privacy; sleep 0.5; shot 37-privacy
launch tips; sleep 0.5; shot 38-tips
launch weather; sleep 4; shot 39-weather
launch news; sleep 6; shot 40-news
launch snip; sleep 0.5; click 263 146; sleep 4; shot 41-snip
launch browser; sleep 0.5; typ "https://example.com"; sleep 8; shot 46-https-example
typ "https://en.wikipedia.org/wiki/India"; sleep 15; shot 47-https-wikipedia
launch terminal; typ clear; typ "write diary.txt Saved on my own disk"; typ disk; sleep 4; shot 54-disk-before
typ reboot; sleep 6; shot 55-rebooting; sleep 4; click 512 600; sleep 1.5
launch terminal; typ clear; typ ls; typ "cat diary.txt"; typ disk; shot 56-after-reboot
launch security; sleep 0.6; shot 42-security
launch text; sleep 0.4; combo meta_l dot; sleep 0.8; shot 48-emoji; key esc
combo meta_l d; sleep 0.6; shot 49-show-desktop
rclick 600 400; sleep 0.6; shot 50-context-menu; key esc
click 966 744; sleep 0.8; shot 51-notifications; key esc
click 868 744; sleep 0.8; shot 52-quick-settings; key esc
combo meta_l d; sleep 0.4; combo alt tab; sleep 0.6; shot 53-after-alttab
launch javascript; sleep 0.6; typ "let a = [1, 2, 3, 4, 5]"; typ "a.map(x => x * x).filter(x => x > 4)"; typ "function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2) }"; typ "fib(20)"; typ "console.log(6 * 7, [1, 2].length)"; sleep 0.5; shot 65-javascript
launch terminal; typ clear; typ linux; typ "./hello"; typ "./primes"; typ "./countdown"; sleep 2; shot 64-linux-binaries
launch terminal; typ clear; typ "./poke"; typ mem; sleep 1; shot 70-memory-protection
typ clear; typ "mkdir /home/projects"; typ "cd projects"; typ "bigfile big.bin 2048"; typ "write plan.txt build the best OS"; typ "cd /"; typ tree; typ df; sleep 1; shot 72-folders
typ clear; typ lsusb; typ usb; typ "ls /usb"; typ "ls /usb/Photos"; typ "cat /usb/Hello from Windows.txt"; typ "cp /usb/report.txt /home/projects"; typ "ls /home/projects"; sleep 1; shot 73-usb-fat32
typ clear; typ "./countdown &"; typ "./countdown &"; typ "bench.exe &"; typ tasks; sleep 4; shot 71-multitasking
launch terminal; typ clear; typ "msgbox.exe"; sleep 1; shot 69-msgbox-first
typ clear; typ exe; typ "hello.exe one two"; sleep 1; shot 66-windows-exe
typ clear; typ "bench.exe"; sleep 2; shot 67-windows-bench
typ clear; typ "notes.exe"; typ "msgbox.exe"; typ stack; sleep 1; shot 68-windows-files-msgbox
launch terminal; typ clear; typ "ls | grep txt | sort"; typ "set name=Tenketsu"; typ 'echo hello from $name > hi.txt'; typ "cat hi.txt"; typ "ps"; typ "uname"; shot 57-tsh2
typ "passwd tenketsu123"; typ "setname Udith"; sleep 0.5; combo meta_l l; sleep 1.2; shot 58-lock-password
typ "wrongpass"; sleep 0.4; shot 59-wrong-password
typ "tenketsu123"; sleep 1.5; shot 60-unlocked
launch browser; sleep 0.5; typ "info.cern.ch"; sleep 4
q '{"execute":"input-send-event","arguments":{"events":[{"type":"btn","data":{"down":true,"button":"wheel-down"}}]}}'; sleep 0.1; q '{"execute":"input-send-event","arguments":{"events":[{"type":"btn","data":{"down":false,"button":"wheel-down"}}]}}'; sleep 0.5
combo meta_l up; sleep 0.3; shot 61-browser-wheel
launch text; typ "Undo test line"; combo ctrl a; sleep 0.3; shot 62-select-all; combo ctrl z; sleep 0.3; shot 63-undo
# Windows 11 shell modules add their own demo steps in tools/demo.d/*.sh
for f in tools/demo.d/*.sh; do [ -f "$f" ] && . "$f"; done
launch disk; sleep 0.5; shot 43-disk
launch backup; sleep 0.5; shot 44-backup
launch timer; sleep 0.5; shot 45-timer
rm -f /tmp/rec; wait $RPID 2>/dev/null
sleep 1
T1=$(date +%s.%N)
for f in /tmp/v/*.ppm; do [ -s "$f" ] || rm -f "$f"; done
N=$(ls /tmp/v/*.ppm | wc -l)
RATE=$(python3 -c "print(max(1.0, $N/($T1-$T0)))")
echo "frames: $N  rate: $RATE"
ffmpeg -loglevel error -y -framerate "$RATE" -pattern_type glob -i "/tmp/v/*.ppm" -vf "fps=30,format=yuv420p" -c:v libx264 -crf 20 shots/tenketsu-os-demo.mp4
kill $QPID 2>/dev/null
echo "=== serial log ==="; cat /tmp/serial.log 2>/dev/null; ls -la shots
