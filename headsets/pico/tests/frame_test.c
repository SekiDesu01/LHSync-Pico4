/* Host test of the Pico frame path (../device/pico_frame.h) with synthetic frames.
 * cc -I ../../common -I ../device frame_test.c -o frame_test && ./frame_test */
#include <assert.h>
#include <string.h>

#include "pico_frame.h"

static uint16_t raw[PF_W * PF_H];
static unsigned char img[PF_W * PF_H] __attribute__((aligned(8)));
static unsigned char hot[1200];
static unsigned short cells[1200];
static int lab[1200];

static void fill(unsigned v) {
  for (int i = 0; i < PF_W * PF_H; i++) raw[i] = (uint16_t)v;
}

static int searched; /* the last frame was left to the station search */

static int frame_at(struct pf_cam_state *s, unsigned long long t_us, char *line) {
  struct bl_bufs b = {img, cells, lab, hot, sizeof hot};
  unsigned peak, raw10 = pf_convert(raw, img, PF_W * PF_H, PF_SHIFT, &peak);
  struct pf_job job;
  int len = pf_line(&b, s, 2, t_us, raw10, img, line, &job);
  searched = !len;
  return len ? len : pf_search(&job, img, line);
}

static int frame(struct pf_cam_state *s, char *line) { return frame_at(s, 123456, line); }

static void square(int x0, int y0, int w, int h) {
  for (int y = y0; y < y0 + h; y++)
    for (int x = x0; x < x0 + w; x++) raw[y * PF_W + x] = 1023;
}

/* Number of spots in an F line; -1: no spot list. */
static int spots(const char *line) {
  int n = -2;
  assert(sscanf(line, "F %*d %*u %*u %*d %d", &n) == 1);
  return n;
}

/* Without the controllers every frame is long: after a second every second one is searched for stations by shape. */
static void alone(void) {
  struct pf_cam_state s = {0};
  char line[PF_LINE];
  fill(300);
  square(100, 200, 16, 16);   /* a station */
  square(300, 100, 4, 4);     /* a speck */
  square(400, 300, 100, 100); /* a lamp */
  square(50, 50, 40, 6);      /* a strip */
  frame_at(&s, 5000000, line); /* seq 0 */
  assert(spots(line) == -1 && !searched);
  frame_at(&s, 5999999, line); /* 1 */
  assert(spots(line) == -1);
  frame_at(&s, 6000000, line); /* 2 */
  int x10, y10, npx, pk;
  assert(searched && spots(line) == 1);
  assert(sscanf(line, "F %*d %*u %*u %*d %*d %d %d %d %d", &x10, &y10, &npx, &pk) == 4);
  assert(x10 == 1080 && y10 == 2080 && npx == 256 && pk == 255);
  frame_at(&s, 6016000, line); /* 3: odd, not searched */
  assert(!searched && spots(line) == -1);

  /* The same station against a bright wall does not stand out. */
  fill(450);
  square(100, 200, 16, 16);
  frame_at(&s, 6033000, line); /* 4 */
  assert(searched && spots(line) == 0);

  /* Controllers on: once two short frames come close together, long frames have no spot list again. */
  fill(28);
  frame_at(&s, 6050000, line);
  fill(300);
  frame_at(&s, 6066000, line);
  fill(28);
  frame_at(&s, 6083000, line);
  assert(!searched);
  fill(300);
  square(100, 200, 16, 16);
  frame_at(&s, 6100000, line);
  assert(!searched && spots(line) == -1);
  /* and the search comes back a second after the alternation ends. */
  frame_at(&s, 7100000, line); /* 9 */
  frame_at(&s, 7116000, line); /* 10 */
  assert(searched && spots(line) == 1);
}

int main(void) {
  assert(pf_cam(0) == 0 && pf_cam(3) == 1 && pf_cam(4) == 2 && pf_cam(5) == 3 && pf_cam(1) == -1);

  struct pf_cam_state s = {0};
  char line[PF_LINE];
  /* The first frame has nothing to compare with: long, no spot list. */
  fill(300);
  frame(&s, line);
  assert(!strcmp(line, "F 2 0 123456 1500 -1\n"));

  /* A short frame with a 4 x 4 saturated spot at x 100..103, y 200..203. */
  fill(28);
  for (int y = 200; y < 204; y++)
    for (int x = 100; x < 104; x++) raw[y * PF_W + x] = 1023;
  int len = frame(&s, line);
  assert(len == (int)strlen(line) && line[len - 1] == '\n');
  int cam, mean, n, x10, y10, npx, pk;
  unsigned seq;
  unsigned long long t;
  assert(sscanf(line, "F %d %u %llu %d %d %d %d %d %d", &cam, &seq, &t, &mean, &n, &x10, &y10, &npx, &pk) == 9);
  assert(cam == 2 && seq == 1 && t == 123456 && n == 1);
  assert(x10 == 1020 && y10 == 2020 && npx == 16 && pk == 255);

  /* The long frame after it has no spot list. */
  fill(300);
  frame(&s, line);
  assert(!strcmp(line, "F 2 2 123456 1500 -1\n"));
  alone();
  puts("pico frame test: ok");
  return 0;
}
