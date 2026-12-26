#!/bin/sh
mkdir -p /mnt/dsp
if ! mountpoint -q /mnt/dsp; then
	dev=/dev/disk/by-partlabel/dsp_b
	n=0
	while [ ! -b "$dev" ] && [ "$n" -lt 15 ]; do
		n=$((n + 1))
		sleep 1
	done
	[ -b "$dev" ] && mount -o ro "$dev" /mnt/dsp || true
fi
