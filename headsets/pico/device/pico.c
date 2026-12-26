/* Pico 4 backend of lhsyncd (headsets/common/headset.h). */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <android/log.h>
#include <sys/system_properties.h>

#include "headset.h"
#include "pico_calib.h"
#include "pico_tap.h"

/* The headset's factory calibration, converted on each request. An lhsync_rig document in OVERRIDE is sent instead. */
#define FACTORY "/mnt/vendor/persist/pvr/mav0"
#define OVERRIDE "/data/adb/lhsync/pico_rig.json"
#define CAL_MAX (256 * 1024)

const char *const hs_capture_name = "picotap";

void hs_log(const char *line) { __android_log_print(ANDROID_LOG_INFO, "LHSync", "%s", line); }

void hs_init(int argc, char **argv) { (void)argc, (void)argv; }

void hs_device_info(char *serial, char *model, char *fw, size_t n) {
  (void)n; /* lhsyncd's fields hold PROP_VALUE_MAX bytes */
  __system_property_get("ro.serialno", serial);
  __system_property_get("ro.build.version.incremental", fw);
  strcpy(model, "Pico 4"); /* headset.json models[].name */
}

/* 1 when a running process has the tap mapped. */
static int tap_loaded(void) {
  DIR *d = opendir("/proc");
  if (!d) return 0;
  struct dirent *e;
  int found = 0;
  while (!found && (e = readdir(d))) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    char p[64], cmd[256], line[512];
    snprintf(p, sizeof p, "/proc/%s/cmdline", e->d_name);
    FILE *f = fopen(p, "r");
    if (!f) continue;
    size_t n = fread(cmd, 1, sizeof cmd - 1, f);
    fclose(f);
    cmd[n] = 0;
    if (!strstr(cmd, "pvrtrackingservice")) continue;
    snprintf(p, sizeof p, "/proc/%s/maps", e->d_name);
    if (!(f = fopen(p, "r"))) continue;
    while (!found && fgets(line, sizeof line, f)) found = strstr(line, PICO_TAP_LIB) != NULL;
    fclose(f);
  }
  closedir(d);
  return found;
}

int hs_self_check(char *msg, size_t n) {
  if (n) msg[0] = 0;
  if (tap_loaded()) return 0;
  snprintf(msg, n, "tap_missing the tracking service runs without the LHSync tap: restart the headset");
  return -1;
}

const char *hs_updater(void) { return NULL; } /* updated from the PC's Modules tab, over adb */
const char *hs_relay_key(void) { return NULL; }
void hs_relay_line(const char *line, size_t len) { (void)line, (void)len; }
void hs_relay_end(void) {}

/* camN of the factory calibration for each camera id 0..3 of the F lines (pico_frame.h, pf_cam). */
static const int factory_cam[4] = {0, 1, 2, 3};

/* A whole file of at most CAL_MAX bytes, NUL-terminated (malloc'd), or NULL. */
static char *read_file(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  char *buf = malloc(CAL_MAX + 1);
  size_t got = buf ? fread(buf, 1, CAL_MAX + 1, f) : 0;
  fclose(f);
  if (!got || got > CAL_MAX) {
    free(buf);
    return NULL;
  }
  buf[got] = 0;
  *len = got;
  return buf;
}

/* The lhsync_rig document of the factory files (malloc'd), or NULL. */
static char *factory_rig(size_t *len) {
  char *out = malloc(CAL_MAX);
  if (!out) return NULL;
  size_t n_head;
  char *head = read_file(PC_HEAD_FILE, &n_head);
  if (!pc_set_head(head)) hs_log("cannot read " PC_HEAD_FILE ": the built-in head origin is used");
  free(head);
  char device[PROP_VALUE_MAX] = "";
  __system_property_get("ro.product.device", device);
  size_t o = (size_t)snprintf(out, CAL_MAX,
                              "{\"kind\":\"lhsync_rig\",\"version\":1,\"dots\":\"dim\",\"blob_px_max\":1600,"
                              "\"headset\":{\"model\":\"Pico 4\",\"codename\":\"%s\"},\"cameras\":[",
                              device);
  for (int id = 0; id < 4; id++) {
    char path[128];
    size_t n;
    struct pc_omni c;
    snprintf(path, sizeof path, "%s/cam%d/sensor.yaml", FACTORY, factory_cam[id]);
    char *text = read_file(path, &n);
    int ok = text && pc_parse(text, &c);
    free(text);
    if (id && o < CAL_MAX) out[o++] = ',';
    int k = ok ? pc_camera(out + o, CAL_MAX - o, id, &c) : -1;
    if (k < 0) {
      free(out);
      return NULL;
    }
    o += (size_t)k;
  }
  o += (size_t)snprintf(out + o, CAL_MAX - o, "]}");
  *len = o;
  return out;
}

int hs_calibration(char **data, size_t *len, char *name, size_t n, const char *use) {
  (void)use;
  if ((*data = read_file(OVERRIDE, len))) {
    snprintf(name, n, "pico_rig.json");
    return 0;
  }
  if ((*data = factory_rig(len))) {
    snprintf(name, n, "factory");
    return 0;
  }
  snprintf(name, n, "no_calibration cannot read %s", FACTORY);
  return -1;
}

/* The reader: a child that copies the tap's messages to lhsyncd. */
static void reader(int out) {
  struct sockaddr_un a;
  socklen_t al = pico_tap_addr(&a);
  int s = socket(AF_UNIX, SOCK_SEQPACKET, 0);
  if (s < 0 || connect(s, (struct sockaddr *)&a, al)) {
    dprintf(out, "W picotap: cannot connect to the tap: %s\n", strerror(errno));
    _exit(1);
  }
  char b[4096];
  for (;;) {
    ssize_t n = recv(s, b, sizeof b, 0);
    if (n <= 0) _exit(n < 0);
    for (ssize_t o = 0, w; o < n; o += w)
      if ((w = write(out, b + o, (size_t)(n - o))) <= 0) _exit(0);
  }
}

pid_t hs_capture_start(int out_fd, char *msg, size_t n) {
  pid_t pid = fork();
  if (pid == 0) {
    setsid();
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGPIPE, SIG_DFL);
    for (int fd = 3; fd < 1024; fd++)
      if (fd != out_fd) close(fd);
    reader(out_fd);
  }
  if (pid > 0) snprintf(msg, n, "lhsight reading the tap in pvrtrackingservice");
  return pid;
}
