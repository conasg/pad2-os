#!/bin/sh
# Wi-Fi power save off while the profile is active (on is the driver default)
. /usr/lib/tuned/functions

set_ps() {
	for d in /sys/class/net/wl*; do
		[ -e "$d" ] && iw dev "${d##*/}" set power_save "$1"
	done
	return 0
}

start() { set_ps off; }
stop() { set_ps on; }

process $@
