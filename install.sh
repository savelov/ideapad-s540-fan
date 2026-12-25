#!/bin/bash
# sudo bash install.sh            install or upgrade, load, start at every boot
# sudo bash install.sh remove     undo everything
set -e
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
N=ideapad-s540-fan M=s540_fan
MOK=/var/lib/shim-signed/mok/MOK.der
cd "$(dirname "$(readlink -f "$0")")"
V=$(sed -n 's/^PACKAGE_VERSION="\(.*\)"$/\1/p' dkms.conf)
command -v dkms >/dev/null || { echo "dkms is missing: sudo apt install dkms"; exit 1; }

remove_all() {    # every installed version, so upgrades leave nothing behind
    modprobe -r $M 2>/dev/null || true
    for v in $(dkms status $N | sed -nE "s#^$N/([^,: ]+).*#\1#p" | sort -u); do
        dkms remove "$N/$v" --all
        rm -f "/usr/src/$N-$v"/{s540_fan.c,Makefile,dkms.conf}
        rmdir "/usr/src/$N-$v" 2>/dev/null || true
    done
}

remove_all
if [ "$1" = remove ]; then echo "removed"; exit; fi
install -d "/usr/src/$N-$V"
install -m644 s540_fan.c Makefile dkms.conf "/usr/src/$N-$V/"
dkms add "$N/$V"
dkms install "$N/$V"        # later kernels are built automatically

if mokutil --sb-state 2>/dev/null | grep -q enabled &&
   mokutil --test-key "$MOK" 2>/dev/null | grep -q 'is not enrolled'; then
    if [ -z "$(mokutil --list-new 2>/dev/null)" ]; then
        echo
        echo "Secure Boot needs your approval of this PC's own signing key."
        echo "Choose a one-time password (8+ letters or digits). You type it once"
        echo "more in the blue screen after the reboot."
        mokutil --import "$MOK"
    fi
    echo
    echo "NOW REBOOT. In the blue 'MOK management' screen choose:"
    echo "  Enroll MOK > Continue > Yes > your password > Reboot"
    echo "The driver then loads by itself. Check it with: sensors 's540_fan-*'"
    exit
fi

if ! modprobe $M; then
    dmesg | grep $M | tail -5
    exit 1
fi
sleep 1
dmesg | grep $M | tail -2
sensors 's540_fan-*'
