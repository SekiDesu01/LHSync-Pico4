/* lhsight (Pico 4): preloaded into pvrtrackingservice, it takes the place of
 * pvr::AlgorithmManager::onFrameAvailable(int, pvr::pvr_frame_item_t const*), reads the frame and calls the original.
 * It does no work until lhsyncd's reader (root) connects. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include <sys/resource.h>
#include <sys/system_properties.h>

#include "pico_frame.h"
#include "pico_tap.h"

#define HOOK _ZN3pvr16AlgorithmManager16onFrameAvailableEiPKNS_16pvr_frame_item_tE
#define STR2(x) #x
#define STR(x) STR2(x)

typedef long (*frame_fn)(void *self, int id, const void *item);
static _Atomic(frame_fn) real_fn;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* client, cameras and buffers */
static int client = -1;
static atomic_int connected;
static struct pf_cam_state cams[PF_CAMS];
static unsigned char img[PF_W * PF_H] __attribute__((aligned(8)));
static unsigned char hot[(PF_W / 16) * (PF_H / 16)];
static unsigned short cells[(PF_W / 16) * (PF_H / 16)];
static int lab[(PF_W / 16) * (PF_H / 16)];
static int shift = PF_SHIFT;
static unsigned frames, raw_peak;

/* The station search runs on one low-priority thread, one waiting frame per camera. The camera threads never wait for
 * it: a frame that finds its camera's slot taken goes without a spot list. */
static struct slot {
  struct pf_job job;
  int full; /* from the copy until its line is sent */
  unsigned char img[PF_W * PF_H];
} slots[PF_CAMS];
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER; /* full flags */
static pthread_cond_t queued = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t send_lock = PTHREAD_MUTEX_INITIALIZER; /* client, against the search thread */

static void send_line(const char *s, int len) {
  /* A full socket drops the line: the camera thread never waits. */
  if (client >= 0 && len > 0) send(client, s, (size_t)len, MSG_DONTWAIT | MSG_NOSIGNAL);
}

/* 1 when the frame in img was taken for the search thread. */
static int queue(const struct pf_job *job) {
  if (pthread_mutex_trylock(&queue_lock)) return 0;
  struct slot *s = &slots[job->cam];
  int ok = !s->full;
  if (ok) {
    s->job = *job;
    memcpy(s->img, img, sizeof s->img);
    s->full = 1;
    pthread_cond_signal(&queued);
  }
  pthread_mutex_unlock(&queue_lock);
  return ok;
}

static void *search(void *arg) {
  (void)arg;
  setpriority(PRIO_PROCESS, (id_t)gettid(), 10);
  static char line[PF_LINE];
  int next = 0;
  pthread_mutex_lock(&queue_lock);
  for (;;) {
    struct slot *s = NULL;
    for (int i = 0; i < PF_CAMS && !s; i++)
      if (slots[(next + i) % PF_CAMS].full) s = &slots[(next + i) % PF_CAMS];
    if (!s) {
      pthread_cond_wait(&queued, &queue_lock);
      continue;
    }
    next = (int)(s - slots + 1) % PF_CAMS;
    pthread_mutex_unlock(&queue_lock);
    int len = pf_search(&s->job, s->img, line);
    pthread_mutex_lock(&send_lock);
    send_line(line, len);
    pthread_mutex_unlock(&send_lock);
    pthread_mutex_lock(&queue_lock);
    s->full = 0;
  }
  return NULL;
}

static void tap(int id, const unsigned char *item) {
  int cam = pf_cam(id);
  if (cam < 0 || !item) return;
  int32_t w, h;
  const uint16_t *buf;
  memcpy(&w, item + 0x08, 4);
  memcpy(&h, item + 0x0C, 4);
  memcpy(&buf, item + 0x60, sizeof buf);
  if (!buf || w != PF_W || h != PF_H) return;
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  unsigned long long t_us = (unsigned long long)ts.tv_sec * 1000000ull + (unsigned long long)ts.tv_nsec / 1000;
  pthread_mutex_lock(&lock);
  if (client >= 0) {
    struct bl_bufs b = {img, cells, lab, hot, sizeof hot};
    unsigned peak;
    unsigned raw10 = pf_convert(buf, img, PF_W * PF_H, shift, &peak);
    char line[PF_LINE];
    struct pf_job job;
    int len = pf_line(&b, &cams[cam], cam, t_us, raw10, img, line, &job);
    if (!len && !queue(&job)) len = pf_format(&job, -1, NULL, line);
    send_line(line, len);
    if (peak > raw_peak) raw_peak = peak;
    /* The largest raw sample tells whether the shift fits: 10-bit data peaks near 1023. */
    if (++frames % 1000 == 0)
      send_line(line, snprintf(line, sizeof line, "I picotap: largest raw sample %u, shift %d\n", raw_peak, shift));
  }
  pthread_mutex_unlock(&lock);
}

long HOOK(void *self, int id, const void *item) {
  if (atomic_load(&connected)) tap(id, item);
  frame_fn f = atomic_load(&real_fn);
  if (!f) {
    f = (frame_fn)dlsym(RTLD_NEXT, STR(HOOK));
    atomic_store(&real_fn, f);
  }
  return f ? f(self, id, item) : 0;
}

/* One reader at a time, root only. */
static void *serve(void *arg) {
  (void)arg;
  struct sockaddr_un a;
  socklen_t al = pico_tap_addr(&a);
  int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  if (s < 0 || bind(s, (struct sockaddr *)&a, al) || listen(s, 1)) {
    if (s >= 0) close(s);
    return NULL;
  }
  for (;;) {
    int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
    if (c < 0) {
      sleep(1);
      continue;
    }
    struct ucred cr;
    socklen_t cl = sizeof cr;
    if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &cl) || cr.uid != 0) {
      close(c);
      continue;
    }
    char v[PROP_VALUE_MAX] = "";
    pthread_mutex_lock(&lock);
    if (__system_property_get("persist.lhsync.pico_shift", v) > 0 && v[0] >= '0' && v[0] <= '8' && !v[1])
      shift = v[0] - '0';
    memset(cams, 0, sizeof cams);
    frames = raw_peak = 0;
    pthread_mutex_lock(&send_lock);
    client = c;
    pthread_mutex_unlock(&send_lock);
    pthread_mutex_unlock(&lock);
    atomic_store(&connected, 1);
    char x[16];
    while (recv(c, x, sizeof x, 0) > 0) {
    }
    atomic_store(&connected, 0);
    pthread_mutex_lock(&lock);
    pthread_mutex_lock(&send_lock);
    client = -1;
    pthread_mutex_unlock(&send_lock);
    pthread_mutex_unlock(&lock);
    close(c);
  }
}

__attribute__((constructor)) static void start(void) {
  unsetenv("LD_PRELOAD"); /* programs the service starts do not load the tap */
  atomic_store(&real_fn, (frame_fn)dlsym(RTLD_NEXT, STR(HOOK)));
  pthread_t t;
  if (!pthread_create(&t, NULL, serve, NULL)) pthread_detach(t);
  if (!pthread_create(&t, NULL, search, NULL)) pthread_detach(t);
}
