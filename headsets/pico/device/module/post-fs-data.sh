#!/system/bin/sh
# After a system update the copied pvrtrackingservice_orig is the old system's: the module is not mounted and is
# disabled until it is installed again.
MODDIR=${0%/*}
if [ "$(getprop ro.build.fingerprint)" != "$(cat "$MODDIR/fingerprint" 2>/dev/null)" ]; then
  touch "$MODDIR/skip_mount" "$MODDIR/disable"
  log -t LHSync "system version changed: module disabled, install it again"
fi
