#!/bin/sh
set -u
test -d /proc/asound/MEIZU20 && exit 0

for mod in pinctrl_sm8550_lpass_lpi snd_soc_cs35l45_i2c snd_soc_lpass_va_macro snd_soc_sc8280xp; do
    modprobe "$mod" 2>/dev/null || true
done

i=0
while [ "$i" -lt 90 ]; do
    echo 1 > /sys/bus/platform/drivers_autoprobe 2>/dev/null || true
    for dev in 988000.i2c 6e80000.pinctrl 6d44000.codec sound; do
        [ -e "/sys/bus/platform/devices/$dev" ] && echo "$dev" > /sys/bus/platform/drivers_probe 2>/dev/null || true
    done
    if [ -d /proc/asound/MEIZU20 ]; then
        echo "m2391-audio-bind: MEIZU20 attached (round $i)"
        exit 0
    fi
    i=$((i + 1))
    sleep 2
done
echo "m2391-audio-bind: timeout waiting for MEIZU20" >&2
exit 0
