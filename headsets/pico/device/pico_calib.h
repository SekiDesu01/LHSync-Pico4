/* Pico 4 factory camera calibration (/mnt/vendor/persist/pvr/mav0/camN/sensor.yaml, omni model with radtan
 * distortion) to lhsync_rig cameras. LHSync has no omni model: a fisheye62 lens is fitted to each camera. No Android
 * calls, so the host test (../tests/calib_test.c) builds it too. */
#ifndef LHSYNC_PICO_CALIB_H
#define LHSYNC_PICO_CALIB_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The head origin in the calibration's body frame, m. x_body is up, y_body is to the left, z_body is back. It is read
 * from the headset's PC_HEAD_FILE (pc_set_head); these are the values of a Pico 4's file, used when it cannot be read.
 * The file's axes are not documented: reading it as (-y_body, x_body, z_body) is inferred, from LHSync-Pico4Ultra and
 * an earlier estimate of the origin. */
#define PC_HEAD_FILE "/system/etc/pvr/config/config_head.txt"
#define PC_HEAD_X (-0.01874)
#define PC_HEAD_Y 0.05057
#define PC_HEAD_Z 0.04309

#define PC_FIT_DEG 88.0 /* the fisheye62 fit covers ray angles up to this */

struct pc_omni {
  double T[16];          /* body from camera, row by row */
  double xi, fu, fv, pu, pv;
  double k1, k2, p1, p2; /* radtan */
  int w, h;
};

struct pc_fish {
  double fx, fy, cx, cy, k[6], p[2];
};

/* The n numbers in [...] after key, or 0 when there are fewer. */
static int pc_list(const char *text, const char *key, double *out, int n) {
  const char *p = strstr(text, key);
  if (!p || !(p = strchr(p, '['))) return 0;
  p++;
  for (int i = 0; i < n; i++) {
    while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t') p++;
    char *end;
    out[i] = strtod(p, &end);
    if (end == p || !isfinite(out[i])) return 0;
    p = end;
  }
  return 1;
}

static int pc_parse(const char *text, struct pc_omni *c) {
  double in[5], d[4], sz[2];
  const char *t = strstr(text, "T_BS:");
  if (!t || !pc_list(t, "data:", c->T, 16) || !pc_list(text, "intrinsics:", in, 5) ||
      !pc_list(text, "distortion_coefficients:", d, 4) || !pc_list(text, "resolution:", sz, 2) ||
      !strstr(text, "camera_model: omni") || !strstr(text, "distortion_model: radtan"))
    return 0;
  c->xi = in[0], c->fu = in[1], c->fv = in[2], c->pu = in[3], c->pv = in[4];
  c->k1 = d[0], c->k2 = d[1], c->p1 = d[2], c->p2 = d[3];
  c->w = (int)sz[0], c->h = (int)sz[1];
  return c->w > 0 && c->h > 0 && c->fu > 0 && c->fv > 0 && c->xi > 0;
}

/* Ray at angle th from the axis, azimuth az, to a pixel. */
static void pc_omni_project(const struct pc_omni *c, double th, double az, double *u, double *v) {
  double m = sin(th) / (cos(th) + c->xi), x = m * cos(az), y = m * sin(az), r2 = x * x + y * y;
  double rad = 1 + c->k1 * r2 + c->k2 * r2 * r2;
  double xd = x * rad + 2 * c->p1 * x * y + c->p2 * (r2 + 2 * x * x);
  double yd = y * rad + c->p1 * (r2 + 2 * y * y) + 2 * c->p2 * x * y;
  *u = c->fu * xd + c->pu;
  *v = c->fv * yd + c->pv;
}

/* Solves the n x n system A x = b in place (Gauss with pivoting); x in b. */
static int pc_solve(double *A, double *b, int n) {
  for (int c = 0; c < n; c++) {
    int best = c;
    for (int r = c + 1; r < n; r++)
      if (fabs(A[r * n + c]) > fabs(A[best * n + c])) best = r;
    if (fabs(A[best * n + c]) < 1e-30) return 0;
    for (int q = 0; q < n; q++) {
      double s = A[c * n + q];
      A[c * n + q] = A[best * n + q], A[best * n + q] = s;
    }
    double s = b[c];
    b[c] = b[best], b[best] = s;
    for (int r = 0; r < n; r++) {
      if (r == c) continue;
      double f = A[r * n + c] / A[c * n + c];
      for (int q = c; q < n; q++) A[r * n + q] -= f * A[c * n + q];
      b[r] -= f * b[c];
    }
  }
  for (int c = 0; c < n; c++) b[c] /= A[c * n + c];
  return 1;
}

static void pc_add(double *A, double *b, const double *row, double y, int n) {
  for (int i = 0; i < n; i++) {
    b[i] += row[i] * y;
    for (int j = 0; j < n; j++) A[i * n + j] += row[i] * row[j];
  }
}

/* The fisheye62 lens (core/rig/lens.cpp) closest to c: the radial terms from the angle polynomial, then the two
 * tangential terms from what is left. */
static int pc_fit(const struct pc_omni *c, struct pc_fish *f) {
  double g = 1 / (1 + c->xi), top = PC_FIT_DEG * M_PI / 180;
  f->fx = c->fu * g, f->fy = c->fv * g, f->cx = c->pu, f->cy = c->pv;
  double A[36] = {0}, b[6] = {0};
  for (int i = 1; i <= 200; i++) {
    double th = top * i / 200, m = sin(th) / (cos(th) + c->xi), r2 = m * m;
    double thd = m * (1 + c->k1 * r2 + c->k2 * r2 * r2) / g;
    double row[6], t2 = th * th, pow = th * t2;
    for (int j = 0; j < 6; j++, pow *= t2) row[j] = pow;
    pc_add(A, b, row, thd - th, 6);
  }
  if (!pc_solve(A, b, 6)) return 0;
  memcpy(f->k, b, sizeof f->k);
  double B[4] = {0}, e[2] = {0};
  for (int i = 1; i <= 40; i++)
    for (int j = 0; j < 24; j++) {
      double th = top * i / 40, az = 2 * M_PI * j / 24, u, v;
      pc_omni_project(c, th, az, &u, &v);
      double t2 = th * th, thd = th, pow = th * t2;
      for (int k = 0; k < 6; k++, pow *= t2) thd += f->k[k] * pow;
      double uu = thd * cos(az), vv = thd * sin(az), r2 = uu * uu + vv * vv;
      double ru[2] = {2 * uu * uu + r2, 2 * uu * vv}, rv[2] = {2 * uu * vv, 2 * vv * vv + r2};
      pc_add(B, e, ru, (u - f->cx) / f->fx - uu, 2);
      pc_add(B, e, rv, (v - f->cy) / f->fy - vv, 2);
    }
  if (!pc_solve(B, e, 2)) return 0;
  f->p[0] = e[0], f->p[1] = e[1];
  return 1;
}

static double pc_head[3] = {PC_HEAD_X, PC_HEAD_Y, PC_HEAD_Z};

/* Sets the head origin from the file's text, its first three numbers. 1 when taken; 0 (and the defaults) for NULL or
 * a text without three numbers within 0.3 m of the body origin. */
static int pc_set_head(const char *text) {
  pc_head[0] = PC_HEAD_X, pc_head[1] = PC_HEAD_Y, pc_head[2] = PC_HEAD_Z;
  double v[3], r2 = 0;
  const char *p = text;
  if (!p) return 0;
  for (int i = 0; i < 3; i++) {
    char *end;
    v[i] = strtod(p, &end);
    if (end == p) return 0;
    r2 += v[i] * v[i];
    p = end;
  }
  if (!(r2 > 0 && r2 < 0.09)) return 0;
  pc_head[0] = v[1], pc_head[1] = -v[0], pc_head[2] = v[2];
  return 1;
}

/* head_from_camera (3 x 4, row by row) from body from camera. Head axes: x right, y up, -z forward. */
static void pc_head_from_camera(const double *T, double *H) {
  for (int q = 0; q < 3; q++) {
    H[q] = -T[4 + q];
    H[4 + q] = T[q];
    H[8 + q] = T[8 + q];
  }
  H[3] = -(T[7] - pc_head[1]);
  H[7] = T[3] - pc_head[0];
  H[11] = T[11] - pc_head[2];
}

/* One entry of "cameras". Returns its length, or -1. */
static int pc_camera(char *out, size_t cap, int id, const struct pc_omni *c) {
  struct pc_fish f;
  double H[12];
  if (!pc_fit(c, &f)) return -1;
  pc_head_from_camera(c->T, H);
  int n = snprintf(out, cap,
                   "{\"id\":%d,\"size\":[%d,%d],\"lens\":{\"model\":\"fisheye62\",\"f\":[%.6f,%.6f],\"c\":[%.6f,%.6f],"
                   "\"k\":[%.9g,%.9g,%.9g,%.9g,%.9g,%.9g],\"p\":[%.9g,%.9g]},\"head_from_camera\":[%.9g,%.9g,%.9g,%.9g,"
                   "%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g]}",
                   id, c->w, c->h, f.fx, f.fy, f.cx, f.cy, f.k[0], f.k[1], f.k[2], f.k[3], f.k[4], f.k[5], f.p[0],
                   f.p[1], H[0], H[1], H[2], H[3], H[4], H[5], H[6], H[7], H[8], H[9], H[10], H[11]);
  return n < 0 || (size_t)n >= cap ? -1 : n;
}

#endif
