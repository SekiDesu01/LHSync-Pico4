/* Installed as /system/bin/pvrtrackingservice: preloads the tap and runs the headset's own program, which the module
 * installer copies to pvrtrackingservice_orig. A .rc "setenv" does not work: init reads .rc files before Magisk mounts.
 * Link dynamically: a static build's execv fails with EFAULT on this headset. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define LIB "/system/lib64/liblhsync_picotap.so"
#define ORIG "/system/bin/pvrtrackingservice_orig"

int main(int argc, char **argv) {
  (void)argc;
  if (!access(LIB, R_OK)) setenv("LD_PRELOAD", LIB, 1);
  execv(ORIG, argv);
  perror("lhsync: pvrtrackingservice wrapper: execv");
  return 1;
}
