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
/* With the Pico controllers the cameras alternate between a short and a long exposure, and the spots are the dots of
 * the short frames (bl_scan). Without them every frame is long: after PF_ALONE_US with no alternation, the station
 * lights are picked out of every second long frame by shape (pf_stations). That search takes milliseconds, so it is
 * left to the caller as a pf_job, to run away from the camera threads. Every second frame: the PC needs frame times
 * that are evenly spaced. */
#define PF_ALONE_US 1000000ull
#define PF_PAIR_US 100000ull /* two short frames this close together: the cameras are alternating */
#define PF_PX_MIN 24         /* area of a station light, px */
#define PF_PX_MAX 1600
#define PF_SIDE_MAX 48       /* width and height, px */
#define PF_RING_MAX 192      /* median of the ring around it: a station stands out from its surroundings */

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
  unsigned long long first_us, short_us, alt_us; /* first frame, last short frame, last alternation (0: none) */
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

/* Median of the pixels between 1.8 r and 3 r + 4 from (cx, cy); 255 when none are in the image. */
static int pf_ring(const unsigned char *img, int cx, int cy, int r) {
  unsigned hist[256] = {0}, n = 0, seen = 0;
  int out = 3 * r + 4, in2 = r * r * 324 / 100, out2 = out * out;
  for (int y = cy - out < 0 ? 0 : cy - out; y <= cy + out && y < PF_H; y++)
    for (int x = cx - out < 0 ? 0 : cx - out; x <= cx + out && x < PF_W; x++) {
      int d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
      if (d2 <= in2 || d2 >= out2) continue;
      hist[img[y * PF_W + x]]++;
      n++;
    }
  for (int v = 0; n && v < 256; v++)
    if ((seen += hist[v]) * 2 >= n) return v;
  return 255;
}

/* The saturated areas of a long frame that look like a station light: small, round, filled, darker around. Marks the
 * pixels it visits in img (BL_SATURATED becomes BL_SATURATED - 1). Returns the number of blobs in o. */
static int pf_stations(unsigned char *img, struct bl_out *o) {
  static int stack[PF_W * PF_H]; /* the caller holds the tap's lock */
  int nbl = 0;
  for (int p = 0; p < PF_W * PF_H && nbl < BL_MAXB; p++) {
    if (img[p] < BL_SATURATED) continue;
    unsigned long long sx = 0, sy = 0;
    int top = 0, np = 0, x0 = PF_W, x1 = 0, y0 = PF_H, y1 = 0;
    img[p] = BL_SATURATED - 1;
    stack[top++] = p;
    while (top) {
      int q = stack[--top], x = q % PF_W, y = q / PF_W;
      np++;
      sx += (unsigned)(x * 10 + 5);
      sy += (unsigned)(y * 10 + 5);
      if (x < x0) x0 = x;
      if (x > x1) x1 = x;
      if (y < y0) y0 = y;
      if (y > y1) y1 = y;
      for (int yy = y ? y - 1 : 0; yy <= y + 1 && yy < PF_H; yy++)
        for (int xx = x ? x - 1 : 0; xx <= x + 1 && xx < PF_W; xx++)
          if (img[yy * PF_W + xx] >= BL_SATURATED) {
            img[yy * PF_W + xx] = BL_SATURATED - 1;
            stack[top++] = yy * PF_W + xx;
          }
    }
    int w = x1 - x0 + 1, h = y1 - y0 + 1, big = w > h ? w : h, small = w > h ? h : w;
    if (np < PF_PX_MIN || np > PF_PX_MAX || big > PF_SIDE_MAX) continue;
    if (2 * big > 3 * small + 2 || 10 * np < 6 * w * h) continue;
    if (pf_ring(img, (x0 + x1) / 2, (y0 + y1) / 2, (big + 1) / 2) > PF_RING_MAX) continue;
    o->sx[nbl] = sx;
    o->sy[nbl] = sy;
    o->np[nbl] = (unsigned)np;
    o->pk[nbl] = 255;
    nbl++;
  }
  return nbl;
}

/* A long frame whose spots are still to be searched. */
struct pf_job {
  int cam, mean10;
  unsigned seq;
  unsigned long long t_us;
};

/* The F line of a frame with nbl blobs; nbl -1: no spot list. */
static int pf_format(const struct pf_job *j, int nbl, const struct bl_out *o, char *line) {
  int L = snprintf(line, PF_LINE, "F %d %u %llu %d %d", j->cam, j->seq, j->t_us, j->mean10, nbl);
  for (int e = 0; e < nbl && L < PF_LINE - 64; e++)
    L += snprintf(line + L, PF_LINE - L, " %llu %llu %u %d", o->sx[e] / o->np[e], o->sy[e] / o->np[e], o->np[e],
                  o->pk[e]);
  line[L++] = '\n';
  line[L] = 0;
  return L;
}

/* The F line of job j from its frame img, which pf_stations marks. One thread at a time. */
static int pf_search(const struct pf_job *j, unsigned char *img, char *line) {
  struct bl_out o;
  int nbl = pf_stations(img, &o);
  return pf_format(j, nbl, &o, line);
}

/* One frame of camera cam at t_us into line (PF_LINE bytes, ends in '\n'); returns its length. 0: line is not written,
 * job is, and its line comes from pf_search, or from pf_format with -1 when the search is skipped. img: PF_W x PF_H
 * 8-bit bytes, 8-byte aligned, the converted frame. */
static int pf_line(const struct bl_bufs *b, struct pf_cam_state *s, int cam, unsigned long long t_us, unsigned raw10,
                   const unsigned char *img, char *line, struct pf_job *job) {
  int is_short = pf_is_short(s, raw10);
  unsigned long long sum = 0;
  for (unsigned i = 0; i < PF_W * PF_H; i += 75) sum += img[i];
  int mean10 = (int)(sum * 10 / ((PF_W * PF_H + 74) / 75));
  unsigned k = s->seq++;
  if (!k) s->first_us = t_us;
  if (is_short) {
    if (s->short_us && t_us - s->short_us < PF_PAIR_US) s->alt_us = t_us;
    s->short_us = t_us;
  }
  int alone = t_us - (s->alt_us ? s->alt_us : s->first_us) >= PF_ALONE_US;
  job->cam = cam;
  job->mean10 = mean10;
  job->seq = k;
  job->t_us = t_us;
  if (alone && !(k & 1)) return 0;
  if (alone || !is_short) return pf_format(job, -1, NULL, line);
  struct bl_out o;
  int nbl = bl_scan(b, PF_W, PF_H, mean10, PF_THR_MIN, &o);
  return pf_format(job, nbl, &o, line);
}

#endif
