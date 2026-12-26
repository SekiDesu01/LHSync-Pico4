/* Pico 4 camera frames: 16-bit image to 8-bit, frame classification and the F line. No Android calls, so the host test
 * (../tests/frame_test.c) builds it too. */
#ifndef LHSYNC_PICO_FRAME_H
#define LHSYNC_PICO_FRAME_H

#include <stdint.h>
#include <stdio.h>

#include "blobs.h"

#define PF_W 640
#define PF_H 480
#define PF_CAMS 4
#define PF_THR_MIN 64   /* lowest threshold of the dim pass, 8-bit */
#define PF_SHIFT 1      /* 16-bit sample >> PF_SHIFT = 8-bit, saturating. The data is 10-bit: 1 keeps faint dots
                         * above PF_THR_MIN and clips the upper half of the range. */
#define PF_LINE 2400

/* The ids AlgorithmManager::onFrameAvailable passes on a Pico 4, to the camera ids 0..3 of the F lines and of the
 * calibration. -1: not a tracking camera. */
static int pf_cam(int id) {
  switch (id) {
    case 0: return 0;
    case 3: return 1;
    case 4: return 2;
    case 5: return 3;
    default: return -1;
  }
}

struct pf_cam_state {
  unsigned seq;
  unsigned prev10; /* mean x 10 of the frame before, 16-bit scale; 0 before the first */
};

/* Converts n samples to dst, saturating; returns the mean of the 16-bit samples x 10 and their largest value. */
static unsigned pf_convert(const uint16_t *src, unsigned char *dst, unsigned n, int shift, unsigned *peak) {
  unsigned long long sum = 0;
  unsigned max = 0;
  for (unsigned i = 0; i < n; i++) {
    unsigned v = src[i];
    sum += v;
    if (v > max) max = v;
    v >>= shift;
    dst[i] = (unsigned char)(v > 255 ? 255 : v);
  }
  *peak = max;
  return (unsigned)(sum * 10 / n);
}

/* The cameras alternate between a short and a long exposure on consecutive frames. A frame under 60 % of the mean of
 * the frame before it is a short one. */
static int pf_is_short(struct pf_cam_state *s, unsigned mean10) {
  unsigned prev = s->prev10;
  s->prev10 = mean10;
  return prev && (unsigned long long)mean10 * 10 < (unsigned long long)prev * 6;
}

/* One frame of camera cam at t_us into line (PF_LINE bytes, ends in '\n'); returns its length. img: PF_W x PF_H 8-bit
 * bytes, 8-byte aligned, the converted frame. */
static int pf_line(const struct bl_bufs *b, struct pf_cam_state *s, int cam, unsigned long long t_us, unsigned raw10,
                   const unsigned char *img, char *line) {
  int is_short = pf_is_short(s, raw10);
  unsigned long long sum = 0;
  for (unsigned i = 0; i < PF_W * PF_H; i += 75) sum += img[i];
  int mean10 = (int)(sum * 10 / ((PF_W * PF_H + 74) / 75));
  unsigned k = s->seq++;
  if (!is_short) return snprintf(line, PF_LINE, "F %d %u %llu %d -1\n", cam, k, t_us, mean10);
  struct bl_out o;
  int nbl = bl_scan(b, PF_W, PF_H, mean10, PF_THR_MIN, &o);
  int L = snprintf(line, PF_LINE, "F %d %u %llu %d %d", cam, k, t_us, mean10, nbl);
  for (int e = 0; e < nbl && L < PF_LINE - 64; e++)
    L += snprintf(line + L, PF_LINE - L, " %llu %llu %u %d", o.sx[e] / o.np[e], o.sy[e] / o.np[e], o.np[e], o.pk[e]);
  line[L++] = '\n';
  line[L] = 0;
  return L;
}

#endif
