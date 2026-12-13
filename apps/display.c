/* Aster local display rendezvous for GTK 3.24's Broadway backend.
 *
 * The control protocol is the little-endian x86-64 ABI described by
 * gdk/broadway/broadway-protocol.h. This is an independent local endpoint,
 * not a web server. There is no network listener, framebuffer stream, browser
 * client or remote keyboard. Only Aster's compositor accesses the backing
 * store. In particular an UPDATE is just a fence: no full-frame copy, tile
 * hashing, or recompression in a second process, even during video playback.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../api.h"

typedef uint32_t Word;
enum { NEW = 0, SYNC = 2, MOUSE = 3, DESTROY = 4, MOVE = 9, GRAB = 10, UNGRAB = 11, FOCUS = 12 };
enum { LIMIT = 20, MAX_WINDOWS = 64 };
typedef struct {
    Word x, y, w, h;
    int live;
} Geometry;
typedef struct {
    int fd, used;
    Word focus;
    Geometry area[MAX_WINDOWS];
    Word request[256];
} Client;
static Client clients[LIMIT];
static int transmit(int fd, Word *reply, int n) {
    reply[0] = n * 4;
    /* Replies are small and private. Never wait for a stalled connection. */
    return send(fd, reply, n * 4, MSG_NOSIGNAL | MSG_DONTWAIT) == n * 4;
}
static int notify(Client *c, Word serial, Word kind, Word id, Word value) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t stamp = (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    Word event[14] = {0, 0, 0, 0, kind, serial, stamp, stamp >> 32, id, value};
    if (kind == 'w') {
        Geometry *a = c->area + id;
        event[9] = a->x;
        event[10] = a->y;
        event[11] = a->w;
        event[12] = a->h;
        return transmit(c->fd, event, 14);
    }
    return transmit(c->fd, event, 10);
}
static int handle(Client *c) {
    Word *req = c->request, serial = req[1], kind = req[2], id = req[0] >= 16 ? req[3] : 0;
    Word reply[7] = {0, serial};
    switch (kind) {
        case NEW:
            if (req[0] < 32)
                return 0;
            for (id = 1; id < MAX_WINDOWS && c->area[id].live; id++)
                ;
            if (id == MAX_WINDOWS)
                return 0;
            c->area[id] = (Geometry){req[3], req[4], req[5], req[6], 1};
            reply[2] = 3;
            reply[3] = id;
            return notify(c, serial, 'w', id, 0) && transmit(c->fd, reply, 4);
        case MOVE:
            if (req[0] < 36 || id >= MAX_WINDOWS || !c->area[id].live)
                return 0;
            if (req[4])
                c->area[id].x = req[5], c->area[id].y = req[6];
            c->area[id].w = req[7];
            c->area[id].h = req[8];
            return notify(c, serial, 'w', id, 0);
        case DESTROY:
            if (id < MAX_WINDOWS)
                c->area[id].live = 0;
            if (id == c->focus)
                c->focus = 0;
            return 1;
        case FOCUS:
            if (id != c->focus) {
                Word previous = c->focus;
                c->focus = id;
                return notify(c, serial, 'f', id, previous);
            }
            return 1;
        case SYNC: reply[2] = 1; return transmit(c->fd, reply, 3);
        case MOUSE:
            reply[2] = 2;
            reply[3] = c->focus;
            return transmit(c->fd, reply, 7);
        case GRAB:
        case UNGRAB: reply[2] = kind == GRAB ? 4 : 5; return transmit(c->fd, reply, 4);
        default: return 1; /* visibility, texture update and native menu hints */
    }
}
static int incoming(Client *c) {
    unsigned char *p = (unsigned char *)c->request;
    int got = recv(c->fd, p + c->used, sizeof(c->request) - c->used, 0);
    if (got < 0)
        return errno == EINTR || errno == EAGAIN;
    if (!got)
        return 0;
    c->used += got;
    while (c->used >= 12) {
        Word size = c->request[0];
        if (size < 12 || size > sizeof(c->request) || (size & 3))
            return 0;
        if (size > (Word)c->used)
            break;
        if (!handle(c))
            return 0;
        c->used -= size;
        memmove(p, p + size, c->used);
    }
    return 1;
}
/* Private parent-to-display control pipe: update existing Broadway screens
 * as well as clients that arrive after a resolution or density change. */
static int updates = -1;
void display_resize(int width, int height) {
    static int w, h;
    if (updates < 0 || (w == width && h == height))
        return;
    Word size[2] = {width, height};
    if (write(updates, size, sizeof size) == sizeof size) {
        w = width;
        h = height;
    }
}
static void listen_local(int server, int width, int height, int control) {
    struct pollfd p[LIMIT + 1];
    p[LIMIT] = (struct pollfd){control, POLLIN, 0};
    for (int i = 0; i < LIMIT; i++)
        p[i] = (struct pollfd){i ? -1 : server, POLLIN, 0};
    for (;;) {
        if (poll(p, LIMIT + 1, -1) < 0) {
            if (errno == EINTR)
                continue;
            return;
        }
        for (int i = 1; i < LIMIT; i++)
            if (p[i].revents && !incoming(clients + i)) {
                close(p[i].fd);
                p[i].fd = -1;
            }
        if (p[LIMIT].revents) {
            Word size[2];
            if (read(control, size, sizeof size) != sizeof size)
                return;
            width = size[0];
            height = size[1];
            for (int i = 1; i < LIMIT; ++i)
                if (p[i].fd >= 0 && !notify(clients + i, 0, 'd', width, height)) {
                    close(p[i].fd);
                    p[i].fd = -1;
                }
        }
        if (p[0].revents & POLLIN) {
            int fd = accept4(server, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
            if (fd < 0)
                continue;
            int i = 1;
            while (i < LIMIT && p[i].fd != -1)
                i++;
            if (i == LIMIT) {
                close(fd);
                continue;
            }
            Client *c = clients + i;
            *c = (Client){.fd = fd};
            if (!notify(c, 0, 'd', width, height)) {
                close(fd);
                continue;
            }
            p[i].fd = fd;
        }
    }
}
int display_start(int width, int height) {
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    const char *run = getenv("XDG_RUNTIME_DIR");
    const char *name = getenv("BROADWAY_DISPLAY");
    int port = name && *name == ':' ? atoi(name + 1) : 0;
    int n = snprintf(addr.sun_path + 1, sizeof(addr.sun_path) - 1, "%s/broadway%d.socket",
                     run ? run : "/tmp/run", port + 1);
    if (n < 0 || n >= (int)sizeof(addr.sun_path) - 1)
        return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    if (bind(fd, (struct sockaddr *)&addr, offsetof(struct sockaddr_un, sun_path) + n + 1) ||
        listen(fd, 16)) {
        close(fd);
        return -1;
    }
    int pair[2];
    if (pipe2(pair, O_NONBLOCK | O_CLOEXEC)) {
        close(fd);
        return -1;
    }
    int child = fork();
    if (!child) {
        close(pair[1]);
        listen_local(fd, width, height, pair[0]);
        _exit(1);
    }
    close(fd);
    close(pair[0]);
    if (child < 0)
        close(pair[1]);
    else
        updates = pair[1];
    return child;
}
