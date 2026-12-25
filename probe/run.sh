#!/bin/bash
# sudo bash probe/run.sh : build, sign and load the probe, record idle, full CPU
# load and cool-down (about 4 minutes) into data/probe.log, then unload it.
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
cd "$(dirname "$(readlink -f "$0")")"
OUT=../data/probe.log; K=/var/lib/shim-signed/mok; D=/sys/kernel/debug/s540_probe
T=$(mktemp -d); PIDS=()
cleanup() { [ ${#PIDS[@]} -gt 0 ] && kill "${PIDS[@]}" 2>/dev/null; rmmod s540_probe 2>/dev/null; rm -rf "$T"; chown "$SUDO_UID:$SUDO_GID" $OUT 2>/dev/null; }
trap cleanup EXIT; trap 'exit 1' INT TERM
cp s540_probe.c Makefile "$T"
make -C "/lib/modules/$(uname -r)/build" M="$T" modules >"$T/log" 2>&1 || { cat "$T/log"; exit 1; }
kmodsign sha512 $K/MOK.priv $K/MOK.der "$T/s540_probe.ko" || exit 1
insmod "$T/s540_probe.ko" || { dmesg | tail -3; exit 1; }
mkdir -p ../data; : > $OUT; S=$SECONDS
snap() { for f in "${@:2}"; do echo "### $1 $((SECONDS-S)) $f cpu=$(cat /sys/bus/pci/drivers/k10temp/*/hwmon/*/temp1_input)" >> $OUT; cat $D/$f >> $OUT 2>&1; done; }
phase() { echo "$1: about $2 s"; local e=$((SECONDS+$2)); snap $1 regs ram; while [ $SECONDS -lt $e ]; do snap $1 mmio regs; sleep 2; done; snap $1 mmio regs ram; }
phase idle 30
for _ in $(seq "$(nproc)"); do (while :; do :; done) & PIDS+=($!); done
phase load 75
kill "${PIDS[@]}"; wait "${PIDS[@]}" 2>/dev/null; PIDS=()
phase cool 75
echo "Done: data/probe.log"
