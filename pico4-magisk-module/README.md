# LHSync Magisk module for a rooted Pico 4

`LHSync-pico.zip` is built from [headsets/pico](../headsets/pico/README.md). Nothing in it is specific to one headset. On
the headset it reads:

- the camera calibration from `/mnt/vendor/persist/pvr/mav0`,
- the head position from `/system/etc/pvr/config/config_head.txt`,
- its own `pvrtrackingservice`, copied into the module at install.

A file `/data/adb/lhsync/pico_rig.json`, when you put one there, is used instead of the factory calibration.

## Install

```sh
adb push LHSync-pico.zip /data/local/tmp/
adb shell su -c "magisk --install-module /data/local/tmp/LHSync-pico.zip"
adb reboot
```

Or pick the zip in the Magisk app (Modules, Install from storage). On the PC, copy `headset.json` and the zip into
`%LOCALAPPDATA%\LHSync\modules\pico\` so that a released LHSync lists the headset.

## Remove

```sh
adb shell su -c "touch /data/adb/modules/lhsync/remove"
adb reboot
```

Tried on one Pico 4 (system 5.13.7). Camera files `cam0` to `cam3` are assumed to be in the same order on every unit.
It works with the Pico controllers on or off.

Build it again with `python tools/build_headsets.py --only pico` and copy `build/headsets/out/LHSync-pico.zip` here.
