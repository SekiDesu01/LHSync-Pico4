# LHSync module installation, Pico 4. The tap needs one function of Pico's tracking library; without it nothing is
# installed.
SYM=_ZN3pvr16AlgorithmManager16onFrameAvailableEiPKNS_16pvr_frame_item_tE
ui_print "- Device: $(getprop ro.product.model) ($(getprop ro.product.device))"
[ "$ARCH" = arm64 ] || abort "! arm64 only"
FOUND=
for f in /system/lib64/libpvrtrackingservice.so /system_ext/lib64/libpvrtrackingservice.so /vendor/lib64/libpvrtrackingservice.so; do
  [ -f "$f" ] && grep -q "$SYM" "$f" && FOUND=$f && break
done
[ -n "$FOUND" ] || abort "! no libpvrtrackingservice.so with the frame function: not a Pico 4, or a system version LHSync does not know"

# The headset's own program. Under an earlier wrapper (this module, or pvrcam_tap) it is pvrtrackingservice_orig.
ORIG=/system/bin/pvrtrackingservice_orig
[ -f "$ORIG" ] || ORIG=/system/bin/pvrtrackingservice
[ -f "$ORIG" ] || abort "! /system/bin/pvrtrackingservice is missing"
grep -q pvrtrackingservice_orig "$ORIG" && abort "! $ORIG is itself a wrapper: remove the module that installed it, reboot, install again"
cp "$ORIG" "$MODPATH/system/bin/pvrtrackingservice_orig" || abort "! cannot copy $ORIG"
getprop ro.build.fingerprint > "$MODPATH/fingerprint"

# Both wrap the same program.
OLD=/data/adb/modules/pvrcam_tap
if [ -d "$OLD" ]; then
  touch "$OLD/remove"
  ui_print "- pvrcam_tap module: marked for removal at the next reboot"
fi

set_perm "$MODPATH/lhsyncd" 0 0 0755
set_perm "$MODPATH/system/bin/pvrtrackingservice" 0 2000 0755 u:object_r:pvrtrackingservice_exec:s0
set_perm "$MODPATH/system/bin/pvrtrackingservice_orig" 0 2000 0755 u:object_r:pvrtrackingservice_exec:s0
set_perm "$MODPATH/system/lib64/liblhsync_picotap.so" 0 0 0644 u:object_r:system_lib_file:s0
mkdir -p /data/adb/lhsync
[ -f /mnt/vendor/persist/pvr/mav0/cam0/sensor.yaml ] || ui_print "! No factory camera calibration found"
ui_print "- Restart the headset to load the camera tap."
