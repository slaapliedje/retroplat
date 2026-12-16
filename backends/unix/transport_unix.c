/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* A later Unix hides sigaction and the rest from strict C89 unless asked
   (SVR4.0 shows them all, and predefines SVR4). */
#if !defined(SVR4) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 500
#endif
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <termios.h>
#include <stdlib.h>
#include "platform.h"

/* SVR4.0's <sys/socket.h> declares none of them. */
#ifdef SVR4
int socket(int domain, int type, int protocol);
int connect(int s, struct sockaddr *name, int namelen);
int getsockopt(int s, int level, int optname, char *optval, int *optlen);
typedef int rp_socklen;
#else
typedef socklen_t rp_socklen;
#endif

/* plat_transport on a System V Release 4 Unix (AMIX, Atari System V):
     "tcp:<host>:<port>"        a socket; <host> a name or an IPv4 address
     "serial:<device>:<baud>"   a tty, raw, 8N1, no flow control
   What 1990 had: gethostbyname, and tty speeds to 38400. */

typedef struct {
    int fd;
    u32 baud;           /* a tty's speed now; 0 for a socket */
} unix_transport;

/* An IPv4 address in dots, its four bytes in out (network order);
   WP_FALSE when s is not one. The resolver is asked only for a name: a
   static program on AMIX has none.

   No htonl or htons in this file: this library's own include/endian.h
   shadows the C library's <endian.h> for anything built against it, so
   glibc's <netinet/in.h> never learns the byte order, takes the machine
   for big-endian and makes them do nothing when optimizing -- right on
   AMIX and Solaris, wrong on a PC, where every connect went to the
   wrong port. The bytes are put in order by hand instead. */
static wp_bool dotted(const char *s, unsigned char out[4])
{
    unsigned long part = 0;
    int n = 0, digits = 0;

    for (;; s++) {
        if (*s >= '0' && *s <= '9') {
            part = part * 10 + (unsigned long)(*s - '0');
            if (part > 255 || ++digits > 3) return WP_FALSE;
        } else if (*s == '.' || *s == '\0') {
            if (digits == 0 || n >= 4) return WP_FALSE;
            out[n++] = (unsigned char)part;
            part = 0;
            digits = 0;
            if (*s == '\0') break;
        } else return WP_FALSE;
    }
    return (wp_bool)(n == 4);
}

static wp_status new_transport(int fd, u32 baud, unix_transport **out)
{
    unix_transport *t = (unix_transport *)mem_alloc((u32)sizeof(unix_transport));

    if (t == NULL) { close(fd); return WP_NOMEM; }
    t->fd = fd;
    t->baud = baud;
    *out = t;
    return WP_OK;
}

static wp_status open_tcp(const char *hostport, u32 connect_timeout_ms, unix_transport **out)
{
    char host[128];
    const char *colon = strrchr(hostport, ':');
    struct sockaddr_in sa;
    size_t n;
    long port;
    int fd, flags, on_err = 0;
    rp_socklen elen = (rp_socklen)sizeof(on_err);

    if (colon == NULL) return WP_ERR;
    n = (size_t)(colon - hostport);
    if (n == 0 || n >= sizeof(host)) return WP_ERR;
    memcpy(host, hostport, n);
    host[n] = '\0';
    port = strtol(colon + 1, NULL, 10);
    if (port < 1 || port > 65535L) return WP_ERR;

    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    {   /* network order, high byte first (see dotted) */
        unsigned char *pb = (unsigned char *)&sa.sin_port;
        pb[0] = (unsigned char)((port >> 8) & 0xFF);
        pb[1] = (unsigned char)(port & 0xFF);
    }
    if (!dotted(host, (unsigned char *)&sa.sin_addr)) {
        struct hostent *h = gethostbyname(host);
        if (h == NULL || h->h_length != 4) return WP_ERR;
        memcpy(&sa.sin_addr, h->h_addr_list[0], 4);
    }

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return WP_ERR;
    flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&sa, (rp_socklen)sizeof(sa)) < 0) {
        struct pollfd pfd;
        /* A connect that waits is EINPROGRESS, or EAGAIN where the
           socket is a stream of System V's. */
        if (errno != EINPROGRESS && errno != EAGAIN) { close(fd); return WP_ERR; }
        pfd.fd = fd;
        pfd.events = POLLOUT;
        if (poll(&pfd, 1, (int)connect_timeout_ms) <= 0
            || getsockopt(fd, SOL_SOCKET, SO_ERROR, (void *)&on_err, &elen) < 0 || on_err != 0) {
            close(fd);
            return WP_ERR;
        }
    }
    fcntl(fd, F_SETFL, flags);
    return new_transport(fd, 0, out);
}

static const u32 k_rates[] = { 38400uL, 19200uL, 9600uL };
#define RATE_COUNT ((u32)(sizeof(k_rates) / sizeof(k_rates[0])))

static tcflag_t speed_of(u32 baud)
{
    switch (baud) {
    case 38400uL: return B38400;
    case 19200uL: return B19200;
    case 9600uL:  return B9600;
    case 4800uL:  return B4800;
    case 2400uL:  return B2400;
    case 1200uL:  return B1200;
    default:      return 0;
    }
}

/* Raw 8N1 at `baud`, modem lines ignored; output drained first so a speed
   change never cuts off bytes already written. SVR4 has no cfmakeraw. */
static wp_status tty_setup(int fd, u32 baud)
{
    struct termios tio;
    tcflag_t sp = speed_of(baud);

    if (sp == 0) return WP_RANGE;
    if (tcgetattr(fd, &tio) != 0) return WP_ERR;
    (void)tcdrain(fd);
    tio.c_iflag = 0;
    tio.c_oflag = 0;
    tio.c_lflag = 0;
    tio.c_cflag = CS8 | CREAD | CLOCAL | sp;
    tio.c_cc[VMIN] = 1;
    tio.c_cc[VTIME] = 0;
    return tcsetattr(fd, TCSANOW, &tio) == 0 ? WP_OK : WP_ERR;
}

static wp_status open_serial(const char *spec, unix_transport **out)
{
    char dev[256], *end;
    const char *colon = strrchr(spec, ':');
    unsigned long baud;
    size_t n;
    int fd;

    if (colon == NULL || colon == spec) return WP_ERR;
    n = (size_t)(colon - spec);
    if (n >= sizeof(dev)) return WP_ERR;
    memcpy(dev, spec, n);
    dev[n] = '\0';
    baud = strtoul(colon + 1, &end, 10);
    if (*end != '\0' || speed_of((u32)baud) == 0) return WP_ERR;
    /* No delay: opening a tty whose carrier is down would wait for it. */
    fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return WP_ERR;
    if (!isatty(fd) || tty_setup(fd, (u32)baud) != WP_OK) { close(fd); return WP_ERR; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
    return new_transport(fd, (u32)baud, out);
}

u32 plat_transport_speeds(plat_transport *t, u32 *rates, u32 cap, u32 *current)
{
    unix_transport *ut = (unix_transport *)t;
    u32 i, n = 0;

    if (current) *current = ut != NULL ? ut->baud : 0;
    if (ut == NULL || ut->baud == 0) return 0;
    for (i = 0; i < RATE_COUNT && n < cap; i++) rates[n++] = k_rates[i];
    return n;
}

wp_status plat_transport_set_speed(plat_transport *t, u32 baud)
{
    unix_transport *ut = (unix_transport *)t;
    u32 i;
    wp_status st;

    if (ut == NULL || ut->baud == 0) return WP_UNSUPPORTED;
    for (i = 0; i < RATE_COUNT; i++) if (k_rates[i] == baud) break;
    if (i == RATE_COUNT) return WP_RANGE;
    st = tty_setup(ut->fd, baud);
    if (st == WP_OK) ut->baud = baud;
    return st;
}

wp_status plat_transport_open(const char *endpoint, u32 connect_timeout_ms, plat_transport **out)
{
    if (strncmp(endpoint, "serial:", 7) == 0) return open_serial(endpoint + 7, (unix_transport **)out);
    if (strncmp(endpoint, "tcp:", 4) == 0) return open_tcp(endpoint + 4, connect_timeout_ms, (unix_transport **)out);
    return WP_UNSUPPORTED;
}

wp_status plat_transport_read(plat_transport *t, u8 *out, u32 out_cap,
                               u32 timeout_ms, u32 *out_len)
{
    unix_transport *ht = (unix_transport *)t;
    struct pollfd pfd;
    int pr;
    int n;

    pfd.fd = ht->fd;
    pfd.events = POLLIN;

    pr = poll(&pfd, 1, (int)timeout_ms);
    if (pr == 0) return WP_TIMEOUT;
    if (pr < 0) return WP_ERR;
    /* Data before hang-up (platform.h): a peer that sends its last bytes
       and closes -- every HTTP/1.0 server, a gateway answering and
       exiting -- gives POLLIN|POLLHUP together, and those bytes are
       still to be read. Only a hang-up with nothing left is WP_ERR.
       And not always with POLLIN: after a reset AMIX reports POLLERR
       alone and still hands over the bytes that came first, so a hang-up
       or an error is read too -- which cannot block, and gives either
       those bytes or the end. */
    if (!(pfd.revents & (POLLIN | POLLHUP | POLLERR))) return WP_TIMEOUT;

    n = read(ht->fd, out, (size_t)out_cap);
    if (n < 0) return WP_ERR;
    if (n == 0) return WP_ERR; /* peer closed */

    if (out_len) *out_len = (u32)n;
    return WP_OK;
}

/* A write whose reader has gone raises SIGPIPE, which would end the
   program; platform.h promises WP_ERR. Ignored at the first write, unless
   the program chose a handler. */
static void ignore_sigpipe_once(void)
{
    static int done = 0;
    struct sigaction now;

    if (done) return;
    done = 1;
    if (sigaction(SIGPIPE, NULL, &now) == 0 && now.sa_handler == SIG_DFL) {
        now.sa_handler = SIG_IGN;
        sigaction(SIGPIPE, &now, NULL);
    }
}

wp_status plat_transport_write(plat_transport *t, const u8 *data, u32 len, u32 timeout_ms)
{
    unix_transport *ut = (unix_transport *)t;
    u32 written = 0;

    ignore_sigpipe_once();
    while (written < len) {
        struct pollfd pfd;
        int pr, n;

        pfd.fd = ut->fd;
        pfd.events = POLLOUT;
        pr = poll(&pfd, 1, (int)timeout_ms);
        if (pr == 0) return WP_TIMEOUT;
        if (pr < 0 || (pfd.revents & (POLLHUP | POLLERR))) return WP_ERR;
        n = (int)write(ut->fd, data + written, (size_t)(len - written));
        if (n < 0) return WP_ERR;
        written += (u32)n;
    }
    return WP_OK;
}

void plat_transport_close(plat_transport *t)
{
    unix_transport *ut = (unix_transport *)t;

    if (ut == NULL) return;
    close(ut->fd);
    mem_free(ut);
}

/* The machine's tty names are not listed yet: a port is chosen by typing
   its device. */
u32 plat_serial_ports(plat_serial_port *out, u32 cap)
{
    WP_UNUSED(out);
    WP_UNUSED(cap);
    return 0;
}

u32 plat_serial_port_speeds(const char *name, u32 *rates, u32 cap, u32 *hard_from)
{
    u32 n;

    WP_UNUSED(name);
    if (hard_from) *hard_from = 0;
    for (n = 0; n < RATE_COUNT && n < cap; n++) rates[n] = k_rates[n];
    return n;
}

wp_bool plat_network_available(void)
{
    return access("/dev/tcp", F_OK) == 0 ? WP_TRUE : WP_FALSE;
}
