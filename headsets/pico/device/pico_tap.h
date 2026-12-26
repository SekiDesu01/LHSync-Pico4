/* Between the tap inside pvrtrackingservice and lhsyncd's reader: an abstract SOCK_SEQPACKET socket, one line per
 * message. */
#ifndef LHSYNC_PICO_TAP_H
#define LHSYNC_PICO_TAP_H

#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>

#define PICO_TAP_NAME "lhsync_picotap"
#define PICO_TAP_LIB "liblhsync_picotap.so"

static socklen_t pico_tap_addr(struct sockaddr_un *a) {
  memset(a, 0, sizeof *a);
  a->sun_family = AF_UNIX;
  memcpy(a->sun_path + 1, PICO_TAP_NAME, sizeof PICO_TAP_NAME - 1); /* sun_path[0] = 0: abstract */
  return (socklen_t)(offsetof(struct sockaddr_un, sun_path) + sizeof PICO_TAP_NAME);
}

#endif
