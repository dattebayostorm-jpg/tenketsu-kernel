#!/bin/bash
# Boots Tenketsu OS in QEMU, drives it with the virtual mouse + keyboard, takes screenshots and records a video.
set -u
ISO=${1:-tenketsu-kernel.iso}
mkdir -p shots /tmp/v
qemu-system-i386 -cdrom "$ISO" -m 256 -vga std -display none -rtc base=localtime \
  -qmp unix:/tmp/q.sock,server,nowait -qmp unix:/tmp/r.sock,server,nowait &
QPID=$!
sleep 1.5
# one persistent QMP connection per socket (a new connection per command dropped ~1 in 5 commands)
mkfifo /tmp/qin /tmp/rin
socat - UNIX-CONNECT:/tmp/q.sock < /tmp/qin > /tmp/qout.log &
socat - UNIX-CONNECT:/tmp/r.sock < /tmp/rin > /dev/null &
exec 3>/tmp/qin 4>/tmp/rin
echo '{"execute":"qmp_capabilities"}' >&3; echo '{"execute":"qmp_capabilities"}' >&4
q()  { echo "$1" >&3; }
shot() { rm -f /tmp/$1.ppm; q "{\"execute\":\"screendump\",\"arguments\":{\"filename\":\"/tmp/$1.ppm\"}}"; for i in $(seq 40); do [ -s /tmp/$1.ppm ] && break; sleep 0.1; done; sleep 0.3; convert /tmp/$1.ppm shots/$1.png; echo "shot $1"; }
key() { q "{\"execute\":\"send-key\",\"arguments\":{\"keys\":[{\"type\":\"qcode\",\"data\":\"$1\"}]}}"; sleep 0.09; }
typ() { echo "$1" | sed 's/./&\n/g' | while IFS= read -r ch; do case "$ch" in " ") key spc;; "*") q '{"execute":"send-key","arguments":{"keys":[{"type":"qcode","data":"shift"},{"type":"qcode","data":"8"}]}}'; sleep 0.09;; "") ;; *) key "$ch";; esac; done; key ret; sleep 0.6; }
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
drag() { home; go $1 $2; btn true; go $3 $4; btn false; sleep 0.3; }

# video recorder on the second QMP socket
touch /tmp/rec
( i=0; while [ -f /tmp/rec ]; do i=$((i+1)); echo "{\"execute\":\"screendump\",\"arguments\":{\"filename\":\"/tmp/v/$(printf %05d $i).ppm\"}}" >&4; sleep 0.12; done ) &
RPID=$!
T0=$(date +%s.%N)

sleep 1.5; shot 0-splash
sleep 3.5; shot 1-desktop
click 52 420; sleep 1; shot 2-about                     # About
click 742 185                                            # close it
click 52 52; sleep 0.5                                   # Terminal
typ sysinfo; typ "calc 12 * 34"; typ date; typ help; shot 3-terminal
typ clear; typ "open paint"; sleep 0.8                   # Terminal opens Paint
click 451 159                                            # cyan
drag 330 240 560 240; drag 445 240 445 420               # a T
click 361 159                                            # red
home; go 600 300; btn true; go 640 330; go 660 380; go 640 430; go 600 450; go 560 430; go 540 380; go 560 330; go 600 300; btn false
sleep 0.4; shot 4-paint
click 52 236; sleep 0.8                                  # Snake
key down; sleep 1.2; key right; sleep 1.4; key up; sleep 1.2; key right; sleep 1.5; shot 5-snake
click 52 328; sleep 2.5                                  # System
drag 700 305 640 200; sleep 1.5; shot 6-system           # drag the window by its title bar
click 66 748; sleep 0.8; shot 7-menu                     # start menu
click 200 748; sleep 1.5; shot 8-final

rm -f /tmp/rec; wait $RPID 2>/dev/null
sleep 1
T1=$(date +%s.%N)
for f in /tmp/v/*.ppm; do [ -s "$f" ] || rm -f "$f"; done
N=$(ls /tmp/v/*.ppm | wc -l)
RATE=$(python3 -c "print(max(1.0, $N/($T1-$T0)))")
echo "frames: $N  rate: $RATE"
ffmpeg -loglevel error -y -framerate "$RATE" -pattern_type glob -i "/tmp/v/*.ppm" -vf "fps=30,format=yuv420p" -c:v libx264 -crf 20 shots/tenketsu-os-demo.mp4
kill $QPID 2>/dev/null
ls -la shots
