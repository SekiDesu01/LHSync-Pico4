/* Host test of the calibration conversion (../device/pico_calib.h).
 *   cc -I ../device calib_test.c -o calib_test -lm && ./calib_test [sensor.yaml...]
 * Without files it checks a made-up camera. */
#include <assert.h>

#include "pico_calib.h"

static const char SAMPLE[] =
    "T_BS:\n  cols: 4\n  rows: 4\n"
    "  data: [ -0.64, 0.48, 0.60, 0.01, 0.60, 0.00, 0.80, 0.10, 0.48, 0.877, -0.36, 0.01, 0, 0, 0, 1]\n"
    "resolution: [640, 480]\ncamera_model: omni\nintrinsics: [3.5, 1050.0, 1050.0, 320.0, 240.0]\n"
    "distortion_model: radtan\ndistortion_coefficients: [1.7,5.5,0.005,-0.002]\n";

/* Largest distance (px) between the omni camera and the fit, over the rays that land in the image. */
static double fit_error(const struct pc_omni *c, const struct pc_fish *f) {
  double worst = 0;
  for (int i = 1; i <= 176; i++)
    for (int j = 0; j < 72; j++) {
      double th = i * 0.5 * M_PI / 180, az = 2 * M_PI * j / 72, u, v;
      pc_omni_project(c, th, az, &u, &v);
      if (u < 0 || v < 0 || u > c->w || v > c->h) continue;
      double a = tan(th) * cos(az), b = tan(th) * sin(az), r = hypot(a, b), t = atan(r), t2 = t * t, thd = t,
             pow = t * t2;
      for (int k = 0; k < 6; k++, pow *= t2) thd += f->k[k] * pow;
      double uu = a * thd / r, vv = b * thd / r, r2 = uu * uu + vv * vv, d = 2 * (uu * f->p[0] + vv * f->p[1]);
      double e = hypot(f->cx + f->fx * (uu + d * uu + r2 * f->p[0]) - u, f->cy + f->fy * (vv + d * vv + r2 * f->p[1]) - v);
      if (e > worst) worst = e;
    }
  return worst;
}

static void check(const char *name, const char *text) {
  struct pc_omni c;
  struct pc_fish f;
  char json[2048];
  assert(pc_parse(text, &c));
  assert(pc_fit(&c, &f));
  double e = fit_error(&c, &f);
  printf("%s: largest fit error %.3f px\n", name, e);
  assert(e < 1.0);
  assert(pc_camera(json, sizeof json, 0, &c) > 0);
}

static void check_head(void) {
  assert(pc_set_head("-0.05 -0.02 0.04\n0.0 0.075 -0.08\n"));
  assert(pc_head[0] == -0.02 && pc_head[1] == 0.05 && pc_head[2] == 0.04);
  assert(!pc_set_head(NULL) && !pc_set_head("1 2") && !pc_set_head("1 0 0"));
  assert(pc_head[0] == PC_HEAD_X && pc_head[1] == PC_HEAD_Y && pc_head[2] == PC_HEAD_Z);
}

int main(int argc, char **argv) {
  struct pc_omni c;
  check_head();
  assert(!pc_parse("camera_model: omni", &c));
  check("sample", SAMPLE);
  for (int i = 1; i < argc; i++) {
    static char text[8192];
    FILE *f = fopen(argv[i], "rb");
    assert(f);
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    check(argv[i], text);
  }
  puts("pico calibration test: ok");
  return 0;
}
