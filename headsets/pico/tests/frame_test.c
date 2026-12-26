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

static int frame(struct pf_cam_state *s, char *line) {
  struct bl_bufs b = {img, cells, lab, hot, sizeof hot};
  unsigned peak, raw10 = pf_convert(raw, img, PF_W * PF_H, PF_SHIFT, &peak);
  return pf_line(&b, s, 2, 123456, raw10, img, line);
}

int main(void) {
  assert(pf_cam(0) == 0 && pf_cam(3) == 1 && pf_cam(4) == 2 && pf_cam(5) == 3 && pf_cam(1) == -1);

  struct pf_cam_state s = {0, 0};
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
  puts("pico frame test: ok");
  return 0;
}
