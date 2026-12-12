#include "core.h"
/* An open description is a capability shared by dup, spawn & SCM_RIGHTS.
 * Sender owns queued capabilities until the receiving table takes a ref. */
#define MAXRIGHT 64
#define LIMIT (1024 * 1024)
static Desc table[MAXDESC];
int used_desc(void) {
    int n = 0;
    for (int i = 0; i < MAXDESC; i++)
        n += !!table[i].type;
    return n;
}
struct Packet {
    Packet *next;
    u32 size, off;
    int count;
    Desc *rights[MAXRIGHT];
    u32 pages[256];
};
struct Channel {
    Desc *peer, *pending[64];
    int count, listen, closed, bound, pid;
    struct sockaddr_un name;
    int addrlen;
    Packet *head, *tail;
    u32 bytes, packets;
};
static int noopfd(int fd) {
    return (unsigned)fd >= MAXFD;
}
Desc *desc(int type, int flags) {
    for (int i = 0; i < MAXDESC; i++)
        if (!table[i].refs) {
            Desc *d = table + i;
            *d = (Desc){.refs = 1, .type = type, .flags = flags & ~O_CLOEXEC};
            return d;
        }
    return NULL;
}
static void packet_drop(Packet *p) {
    for (int i = 0; i < p->count; i++)
        close_desc(p->rights[i]);
    for (int i = 0; i < (p->size + 4095) / 4096; i++)
        pfree(p->pages[i]);
    drop(p);
}
void chan_close(Desc *d) {
    Channel *c = d->ch;
    if (!c)
        return;
    if (c->peer && c->peer->ch)
        c->peer->ch->peer = NULL, c->peer->ch->closed = 1;
    for (int i = 0; i < c->count; i++)
        close_desc(c->pending[i]);
    while (c->head) {
        Packet *p = c->head;
        c->head = p->next;
        packet_drop(p);
    }
    drop(c);
    wake();
}
void close_desc(Desc *d) {
    if (!d || --d->refs)
        return;
    if (d->type == D_FILE && d->file) {
        if (d->file->refs == 1 && prefix(d->file->path, DOCS "/"))
            sync_docs();
        release(d->file);
    }
    if (d->type == D_UNIX)
        chan_close(d);
    if (d->type == D_UDP || d->type == D_TCP)
        inet_close(d);
    if (d->type == D_POLL)
        drop(d->aux);
    d->type = 0;
}
void close_fd(Proc *p, int fd) {
    if (noopfd(fd))
        return;
    Desc *d = p->fds[fd].d;
    if (d && d->file)
        release_locks(d->file, p->pid);
    p->fds[fd] = (Fd){};
    close_desc(d);
}
int assign(Proc *p, int start, Desc *d, int cloexec) {
    if (start < 0 || !d)
        return -EBADF;
    for (int i = start; i < MAXFD; i++)
        if (!p->fds[i].d) {
            p->fds[i] = (Fd){d, cloexec ? FD_CLOEXEC : 0};
            d->refs++;
            return i;
        }
    return -EMFILE;
}
int install(Desc *d, int flags) {
    if (!d)
        return -ENFILE;
    int fd = assign(P, 0, d, flags & O_CLOEXEC);
    close_desc(d);
    return fd;
}
static Desc *unix_new(int kind, int flags) {
    Desc *d = desc(D_UNIX, O_RDWR | (flags & O_NONBLOCK));
    if (!d)
        return NULL;
    d->ch = page();
    d->kind = kind;
    d->ch->pid = P->pid;
    return d;
}
int socket_k(int family, int type, int prot) {
    int kind = type & 15;
    if (family == AF_UNIX)
        return install(unix_new(kind, type), type);
    if (family != AF_INET)
        return -EAFNOSUPPORT;
    if (kind != SOCK_STREAM && kind != SOCK_DGRAM)
        return -EPROTONOSUPPORT;
    Desc *d = desc(kind == SOCK_STREAM ? D_TCP : D_UDP, O_RDWR | (type & O_NONBLOCK));
    if (!d)
        return -ENFILE;
    d->kind = kind;
    int rc = inet_create(d);
    if (rc) {
        close_desc(d);
        return rc;
    }
    return install(d, type);
}
int pair_k(int type, int *fd, int pipe) {
    Desc *a = unix_new(type & 15, type), *b = unix_new(type & 15, type);
    if (!a || !b) {
        close_desc(a);
        close_desc(b);
        return -ENFILE;
    }
    a->ch->peer = b;
    b->ch->peer = a;
    if (pipe)
        a->flags &= ~O_ACCMODE, b->flags = (b->flags & ~O_ACCMODE) | O_WRONLY;
    int i = install(a, type), j = install(b, type);
    if (i < 0 || j < 0) {
        close_fd(P, i);
        close_fd(P, j);
        return -EMFILE;
    }
    fd[0] = i;
    fd[1] = j;
    return 0;
}
static Desc *find_address(const void *b, int len) {
    if (!b || len < 2 || len > sizeof(struct sockaddr_un))
        return NULL;
    for (int i = 0; i < MAXDESC; i++) {
        Desc *d = table + i;
        if (d->type == D_UNIX && d->refs && d->ch->bound && d->ch->addrlen == len &&
            !memcmp(b, &d->ch->name, len))
            return d;
    }
    return NULL;
}
int socket_op(int op, Desc *d, void *a, u64 b, void *c, void *e) {
    if (!d)
        return -EBADF;
    if (op == SYS_getsockopt && (int)(u64)a == SOL_SOCKET && b != SO_ERROR) {
        int k = 0;
        switch (b) {
            case SO_TYPE: k = d->kind; break;
            case SO_DOMAIN: k = d->type == D_UNIX ? AF_UNIX : AF_INET; break;
            case SO_RCVBUF:
            case SO_SNDBUF: k = 262144; break;
            case SO_PEERCRED:
                if (d->type == D_UNIX && e && *(u32 *)e >= sizeof(struct ucred)) {
                    *(struct ucred *)c = (struct ucred){d->ch->peer ? d->ch->peer->ch->pid : 0, 1000, 1000};
                    *(u32 *)e = sizeof(struct ucred);
                    return 0;
                }
                return -EINVAL;
            case SO_PROTOCOL: k = d->type == D_TCP ? 6 : d->type == D_UDP ? 17 : 0; break;
        }
        if (!e || !c || *(u32 *)e < 4)
            return -EINVAL;
        *(int *)c = k;
        *(u32 *)e = 4;
        return 0;
    }
    if (d->type == D_TCP || d->type == D_UDP)
        return inet_op(op, d, a, b, c, e);
    if (d->type != D_UNIX)
        return -ENOTSOCK;
    Channel *ch = d->ch;
    switch (op) {
        case SYS_bind: {
            if (b > sizeof ch->name || b < 2)
                return -EINVAL;
            if (find_address(a, b))
                return -EADDRINUSE;
            memcpy(&ch->name, a, b);
            ch->addrlen = b;
            ch->bound = 1;
            return 0;
        }
        case SYS_listen: ch->listen = 1; return 0;
        case SYS_connect: {
            Desc *server = find_address(a, b);
            if (!server || !server->ch->listen)
                return -ECONNREFUSED;
            Channel *sc = server->ch;
            if (sc->count >= 64)
                return -EAGAIN;
            Desc *other = unix_new(server->kind, 0);
            if (!other)
                return -ENFILE;
            ch->peer = other;
            other->ch->peer = d;
            other->ch->pid = sc->pid;
            other->ch->name = sc->name;
            other->ch->addrlen = sc->addrlen;
            sc->pending[sc->count++] = other;
            wake();
            return 0;
        }
        case SYS_accept:
        case SYS_accept4: {
            if (!ch->listen)
                return -EINVAL;
            while (!ch->count) {
                if (d->flags & O_NONBLOCK)
                    return -EAGAIN;
                if (pause_until(MAXTIME))
                    return -EINTR;
            }
            Desc *other = ch->pending[0];
            memmove(ch->pending, ch->pending + 1, --ch->count * sizeof(Desc *));
            if (a && b) {
                struct sockaddr_un *v = a;
                v->sun_family = AF_UNIX;
                *(u32 *)b = 2;
            }
            int flags = op == SYS_accept4 ? (int)(u64)c : 0;
            other->flags |= flags & O_NONBLOCK;
            return install(other, flags);
        }
        case SYS_getpeername:
        case SYS_getsockname: {
            Channel *side = op == SYS_getpeername && ch->peer ? ch->peer->ch : ch;
            u32 k = side->addrlen ?: 2;
            side->name.sun_family = AF_UNIX;
            memcpy(a, &side->name, min(*(u32 *)b, k));
            *(u32 *)b = k;
            return 0;
        }
        case SYS_getsockopt:
            *(int *)c = 0;
            *(u32 *)e = 4;
            return 0;
        case SYS_setsockopt: return 0;
        case SYS_shutdown:
            ch->closed = 1;
            if (ch->peer)
                ch->peer->ch->closed = 1;
            wake();
            return 0;
    }
    return -ENOSYS;
}
static void pktcopy(Packet *p, int send, struct msghdr *m, u32 n) {
    u32 pos = p->off;
    for (int i = 0; i < m->msg_iovlen && n; i++) {
        u32 k = min((size_t)n, m->msg_iov[i].iov_len);
        u8 *b = m->msg_iov[i].iov_base;
        while (k) {
            u32 size = min(k, 4096 - (pos & 4095));
            void *mem = ptr(p->pages[pos >> 12]) + (pos & 4095);
            if (send)
                memcpy(mem, b, size);
            else
                memcpy(b, mem, size);
            k -= size;
            n -= size;
            pos += size;
            b += size;
        }
    }
}
static i64 unix_io(Desc *d, int send, struct msghdr *m, int flags, int size) {
    Channel *c = d->ch;
    int nb = (d->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);
    if (send) {
        for (;;) {
            if (!c->peer || c->closed)
                return -EPIPE;
            Channel *peer = c->peer->ch;
            if (peer->bytes < LIMIT && peer->packets < 512)
                break;
            if (nb)
                return -EAGAIN;
            if (pause_until(MAXTIME))
                return -EINTR;
        }
        if (size > LIMIT) {
            if (d->kind == SOCK_STREAM)
                size = LIMIT;
            else
                return -EMSGSIZE;
        }
        Packet *p = page();
        for (struct cmsghdr *h = CMSG_FIRSTHDR(m); h; h = CMSG_NXTHDR(m, h)) {
            if (h->cmsg_len < CMSG_LEN(0) || (void *)h + h->cmsg_len > m->msg_control + m->msg_controllen) {
                packet_drop(p);
                return -EINVAL;
            }
            if (h->cmsg_level != SOL_SOCKET || h->cmsg_type != SCM_RIGHTS)
                continue;
            int n = (h->cmsg_len - CMSG_LEN(0)) / 4;
            for (int j = 0; j < n; j++) {
                Desc *f = fdget(((int *)CMSG_DATA(h))[j]);
                if (!f || p->count >= MAXRIGHT) {
                    packet_drop(p);
                    return -EBADF;
                }
                p->rights[p->count++] = f;
                f->refs++;
            }
        }
        p->size = size;
        for (int i = 0; i < (size + 4095) / 4096; i++)
            p->pages[i] = palloc();
        pktcopy(p, 1, m, size);
        Channel *q = c->peer->ch;
        if (q->tail)
            q->tail->next = p;
        else
            q->head = p;
        q->tail = p;
        q->bytes += size;
        q->packets++;
        wake();
        return size;
    }
    while (!c->head) {
        if (c->closed)
            return 0;
        if (nb)
            return -EAGAIN;
        if (pause_until(MAXTIME))
            return -EINTR;
    }
    Packet *p = c->head;
    int n = min((u32)size, p->size - p->off);
    int cut = n < p->size - p->off && d->kind != SOCK_STREAM;
    m->msg_flags = cut ? MSG_TRUNC : 0;
    m->msg_namelen = 0;
    size_t room = m->msg_controllen;
    m->msg_controllen = 0;
    if (p->count && !p->off) {
        int take = room >= CMSG_LEN(4) && m->msg_control ? min((int)(room - CMSG_LEN(0)) / 4, p->count) : 0;
        if (take) {
            struct cmsghdr *h = m->msg_control;
            h->cmsg_level = SOL_SOCKET;
            h->cmsg_type = SCM_RIGHTS;
            int i = 0;
            for (; i < take; i++) {
                int fd = assign(P, 0, p->rights[i], flags & MSG_CMSG_CLOEXEC);
                if (fd < 0)
                    break;
                ((int *)CMSG_DATA(h))[i] = fd;
            }
            take = i;
            h->cmsg_len = CMSG_LEN(take * 4);
            m->msg_controllen = min(room, CMSG_SPACE(take * 4));
        }
        if (take < p->count)
            m->msg_flags |= MSG_CTRUNC;
    }
    pktcopy(p, 0, m, n);
    int r = (flags & MSG_TRUNC) && cut ? p->size : n;
    if (!(flags & MSG_PEEK)) {
        p->off += n;
        c->bytes -= n;
        if (p->off == p->size || cut) {
            c->bytes -= p->size - p->off;
            c->head = p->next;
            if (!c->head)
                c->tail = NULL;
            c->packets--;
            packet_drop(p);
        }
        wake();
    }
    return r;
}
static void check_timer(Desc *d) {
    u64 n = now();
    if (d->next && n >= d->next) {
        u64 count = d->period ? 1 + (n - d->next) / d->period : 1;
        d->value += count;
        d->next = d->period ? d->next + count * d->period : 0;
    }
}
int ready(Desc *d) {
    if (!d)
        return POLLNVAL;
    switch (d->type) {
        case D_FILE:
            return (d->file && d->file->kind == N_INPUT) ? (has_event() ? POLLIN : 0) : (POLLIN | POLLOUT);
        case D_UNIX: {
            Channel *c = d->ch;
            if (c->listen)
                return c->count ? POLLIN : 0;
            int m = c->head ? POLLIN : 0;
            if (c->closed)
                m |= POLLHUP | POLLIN | POLLRDHUP;
            if (c->peer && c->peer->ch->bytes < LIMIT && c->peer->ch->packets < 512)
                m |= POLLOUT;
            return m;
        }
        case D_TCP:
        case D_UDP: return inet_ready(d);
        case D_TIMER: check_timer(d); return d->value ? POLLIN : 0;
        case D_EVENT: return (d->value ? POLLIN : 0) | POLLOUT;
        case D_PID:
            for (int i = 0; i < MAXPROC; i++)
                if (procs[i].pid == d->value)
                    return procs[i].exited ? POLLIN : 0;
            return POLLHUP;
    }
    return 0;
}
static i64 single(Desc *d, int wr, void *buf, u64 n, i64 pos) {
    if (!d)
        return -EBADF;
    if (!n)
        return 0;
    if (!USER_OK(buf, n))
        return -EFAULT;
    if (d->type == D_FILE) {
        Node *f = d->file;
        switch (f->kind) {
            case N_LOG:
                if (wr)
                    putsn(buf, min(n, 32768UL));
                return wr ? n : 0;
            case N_NULL: return wr ? n : 0;
            case N_ZERO:
                if (!wr)
                    memset(buf, 0, n);
                return n;
            case N_INPUT:
                if (wr)
                    return -EINVAL;
                return has_event() && n >= sizeof(Event) && native(AS_EVENT, (u64)buf, 0, 0, 0, 0, 0) > 0
                           ? sizeof(Event)
                           : -EAGAIN;
            case N_AUDIO: return wr ? native(AS_AUDIO, (u64)buf, n, 0, 0, 0, 0) : -EINVAL;
            case N_RANDOM:
                if (!wr)
                    for (u64 i = 0; i < n; i += 4) {
                        u32 x = random32();
                        memcpy(buf + i, &x, min(n - i, 4UL));
                    }
                return n;
            default: break;
        }
        if (S_ISDIR(f->mode))
            return -EISDIR;
        if ((wr && (d->flags & O_ACCMODE) == O_RDONLY) || (!wr && (d->flags & O_ACCMODE) == O_WRONLY))
            return -EBADF;
        i64 off = pos < 0 ? d->pos : pos;
        if (wr && (d->flags & O_APPEND))
            off = f->len;
        i64 k = wr ? nwrite(f, off, buf, n) : nread(f, off, buf, n);
        if (pos < 0 && k > 0)
            d->pos = off + k;
        return k;
    }
    if (d->type == D_EVENT || d->type == D_TIMER) {
        if (n < 8)
            return -EINVAL;
        if (wr) {
            if (d->type != D_EVENT)
                return -EINVAL;
            d->value += *(u64 *)buf;
            wake();
        } else {
            while (!(ready(d) & POLLIN)) {
                if (d->flags & O_NONBLOCK)
                    return -EAGAIN;
                if (pause_until(d->next ?: MAXTIME) == -EINTR)
                    return -EINTR;
            }
            if (d->kind & EFD_SEMAPHORE)
                *(u64 *)buf = 1, d->value--;
            else
                *(u64 *)buf = d->value, d->value = 0;
        }
        return 8;
    }
    return -EAGAIN;
}
i64 doio(Desc *d, int wr, struct msghdr *m, int flags) {
    if (!d)
        return -EBADF;
    if (!m || m->msg_iovlen > 1024)
        return -EINVAL;
    u64 total = 0;
    for (int i = 0; i < m->msg_iovlen; i++) {
        struct iovec *v = &m->msg_iov[i];
        if (v->iov_len && !USER_OK(v->iov_base, v->iov_len))
            return -EFAULT;
        total += v->iov_len;
        if (total > INT_MAX)
            return -EINVAL;
    }
    d->refs++;
    i64 rc = 0;
    if (d->type == D_UDP || d->type == D_TCP)
        rc = inet_io(d, wr, m, flags);
    else if (d->type == D_UNIX)
        rc = unix_io(d, wr, m, flags, total);
    else
        for (int i = 0; i < m->msg_iovlen; i++) {
            struct iovec *v = &m->msg_iov[i];
            i64 k = single(d, wr, v->iov_base, v->iov_len, -1);
            if (k < 0) {
                if (!rc)
                    rc = k;
                break;
            }
            rc += k;
            if (k < v->iov_len)
                break;
        }
    close_desc(d);
    return rc;
}
i64 transfer(int fd, int wr, void *buf, i64 len, i64 off) {
    Desc *d = fdget(fd);
    if (!d)
        return -EBADF;
    if (!len)
        return 0;
    if (d->type == D_FILE || off >= 0)
        return single(d, wr, buf, len, off);
    struct iovec v = {buf, len};
    struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1};
    return doio(d, wr, &m, 0);
}
int poll_k(void *buf, int count, u64 ns) {
    if (count < 0 || count > 8192)
        return -EINVAL;
    struct pollfd *pf = buf;
    u64 until = now() + ns;
    for (;;) {
        int n = 0;
        u64 next = until;
        for (int i = 0; i < count; i++) {
            struct pollfd *p = pf + i;
            p->revents = 0;
            if (p->fd < 0)
                continue;
            Desc *d = fdget(p->fd);
            int m = ready(d);
            if (d && d->type == D_TIMER && d->next)
                next = min(next, d->next);
            if (m & POLLIN)
                m |= POLLRDNORM;
            if (m & POLLOUT)
                m |= POLLWRNORM;
            p->revents = m & (p->events | POLLHUP | POLLERR | POLLNVAL);
            if (p->revents)
                n++;
        }
        if (n || !ns || now() >= until)
            return n;
        if (pause_until(next) == -EINTR)
            return -EINTR;
    }
}
int select_k(int n, fd_set *r, fd_set *w, fd_set *e, u64 ns) {
    if (n < 0 || n > MAXFD)
        return -EINVAL;
    struct pollfd pf[MAXFD];
    int k = 0;
    for (int i = 0; i < n; i++) {
        int mask = ((r && FD_ISSET(i, r)) ? POLLIN : 0) | ((w && FD_ISSET(i, w)) ? POLLOUT : 0) |
                   ((e && FD_ISSET(i, e)) ? POLLPRI : 0);
        if (mask)
            pf[k++] = (struct pollfd){i, mask, 0};
    }
    int t = poll_k(pf, k, ns);
    if (t < 0)
        return t;
    int bytes = ((n + 63) / 64) * 8;
    if (r)
        memset(r, 0, bytes);
    if (w)
        memset(w, 0, bytes);
    if (e)
        memset(e, 0, bytes);
    int cnt = 0;
    for (int j = 0; j < k; j++) {
        int x = pf[j].revents, i = pf[j].fd;
        if (x & POLLNVAL)
            return -EBADF;
        if (r && (x & (POLLIN | POLLHUP | POLLERR)) && (pf[j].events & POLLIN))
            FD_SET(i, r), cnt++;
        if (w && (x & (POLLOUT | POLLERR)) && (pf[j].events & POLLOUT))
            FD_SET(i, w), cnt++;
        if (e && (x & POLLPRI))
            FD_SET(i, e), cnt++;
    }
    return cnt;
}
typedef struct {
    int fd;
    struct epoll_event ev;
} Watch;
int epoll_op(Desc *d, int op, int fd, struct epoll_event *ev) {
    if (!d || d->type != D_POLL)
        return -EBADF;
    if (!d->aux)
        d->aux = page();
    Watch *arr = d->aux;
    int i = 0;
    for (; i < d->pos; i++)
        if (arr[i].fd == fd)
            break;
    if (op == EPOLL_CTL_DEL) {
        if (i == d->pos)
            return -ENOENT;
        arr[i] = arr[--d->pos];
        return 0;
    }
    if (i == d->pos && op == EPOLL_CTL_MOD)
        return -ENOENT;
    if (i == d->pos && i >= 4096 / sizeof(Watch))
        return -ENOSPC;
    if (i == d->pos)
        d->pos++;
    arr[i] = (Watch){fd, *ev};
    wake();
    return 0;
}
int epoll_wait_k(Desc *d, struct epoll_event *ev, int n, int timeout) {
    if (!d || d->type != D_POLL)
        return -EBADF;
    struct pollfd pf[256];
    Watch *arr = d->aux;
    int total = d->pos;
    for (int i = 0; i < total; i++)
        pf[i] = (struct pollfd){arr[i].fd, arr[i].ev.events, 0};
    int cnt = poll_k(pf, total, timeout < 0 ? MAXTIME : timeout * MS);
    if (cnt < 0)
        return cnt;
    int k = 0;
    for (int i = 0; i < total && k < n; i++)
        if (pf[i].revents && i < d->pos) {
            ev[k] = arr[i].ev;
            ev[k++].events = pf[i].revents;
        }
    return k;
}
int ioctl_k(Desc *d, u64 op, void *arg) {
    if (!d)
        return -EBADF;
    switch (op) {
        case FIONBIO:
            if (*(int *)arg)
                d->flags |= O_NONBLOCK;
            else
                d->flags &= ~O_NONBLOCK;
            return 0;
        case FIONREAD:
            if (d->type == D_TCP || d->type == D_UDP)
                return inet_op(SYS_ioctl, d, arg, op, NULL, NULL);
            *(int *)arg = d->ch ? d->ch->bytes : d->file ? max(0L, (i64)d->file->len - d->pos) : 0;
            return 0;
        case FIOCLEX:
        case FIONCLEX: return 0;
    }
    return -ENOTTY;
}
/* BSD flock belongs to an open description, including its dup references. */
int file_flock(Desc *d, int op) {
    if (!d || !d->file)
        return -EBADF;
    op &= ~LOCK_NB;
    if (op == LOCK_UN) {
        d->flock = 0;
        return 0;
    }
    if (op != LOCK_SH && op != LOCK_EX)
        return -EINVAL;
    for (int i = 0; i < MAXDESC; i++) {
        Desc *other = table + i;
        if (other != d && other->refs && other->file == d->file && other->flock &&
            (op == LOCK_EX || other->flock == LOCK_EX))
            return -EAGAIN;
    }
    d->flock = op;
    return 0;
}
