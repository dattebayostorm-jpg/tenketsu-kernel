#!/bin/bash
# Build BusyBox (one static i386 Linux program with a shell + 300 commands) from its official source,
# configured for Tenketsu: static, no line-editing (Tenketsu's terminal does the editing), applets run inside the shell.
# Output: build/bb/busybox
set -e
V=1.36.1
mkdir -p build/bb && cd build/bb
if [ -f busybox ]; then echo "busybox already built"; exit 0; fi
if [ ! -d src ]; then
  if curl -fsSL --retry 3 --max-time 120 -o bb.tar.bz2 "https://busybox.net/downloads/busybox-$V.tar.bz2"; then
    mkdir src && tar xjf bb.tar.bz2 -C src --strip-components=1
  else
    curl -fsSL --retry 3 --max-time 120 -o bb.tgz "https://github.com/mirror/busybox/archive/refs/tags/1_36_1.tar.gz"
    mkdir src && tar xzf bb.tgz -C src --strip-components=1
  fi
fi
cd src
make defconfig >/dev/null
set_cfg() { sed -i "/^$1=/d; /^# $1 is not set/d" .config; echo "$1=$2" >> .config; }
off_cfg() { sed -i "/^$1=/d; /^# $1 is not set/d" .config; echo "# $1 is not set" >> .config; }
set_cfg CONFIG_STATIC y
set_cfg CONFIG_EXTRA_CFLAGS '"-m32 -march=i686"'
set_cfg CONFIG_EXTRA_LDFLAGS '"-m32"'
set_cfg CONFIG_FEATURE_SH_STANDALONE y
set_cfg CONFIG_FEATURE_PREFER_APPLETS y
set_cfg CONFIG_AR y
set_cfg CONFIG_TAR y
set_cfg CONFIG_UNXZ y
set_cfg CONFIG_FEATURE_SEAMLESS_XZ y
set_cfg CONFIG_FEATURE_SEAMLESS_GZ y
set_cfg CONFIG_WGET y
set_cfg CONFIG_SHA256SUM y
set_cfg CONFIG_AWK y
set_cfg CONFIG_TR y
off_cfg CONFIG_FEATURE_EDITING
off_cfg CONFIG_TC                 # does not build with new kernel headers
off_cfg CONFIG_FEATURE_TC_INGRESS
off_cfg CONFIG_SHA1_HWACCEL
off_cfg CONFIG_SHA256_HWACCEL
yes "" | make oldconfig >/dev/null 2>&1 || true
make -j"$(nproc)" busybox 2>&1 | tail -15
cp busybox ../busybox
file ../busybox
ls -la ../busybox
