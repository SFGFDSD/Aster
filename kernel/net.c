#include "core.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/etharp.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "netif/ethernet.h"
/* 82540EM (VirtualBox Intel PRO/1000 MT Desktop and QEMU e1000). */
#define RINGS 128
struct Rx {
    u64 address;
    u16 len, sum;
    volatile u8 flags;
    u8 err;
    u16 vlan;
} PACK;
struct Tx {
    u64 address;
    u16 len;
    u8 offset, command;
    volatile u8 status;
    u8 start;
    u16 vlan;
} PACK;
static struct Rx rx[RINGS] AL(4096);
static struct Tx tx[RINGS] AL(4096);
static u8 rb[RINGS][2048] AL(4096), tb[RINGS][2048] AL(4096);
static volatile u32 *regs;
static int ri, ti;
static struct netif iface;
#define REG(x) regs[(x) / 4]
u32_t sys_now(void) {
    return now() / MS;
}
static err_t e_send(struct netif *net, struct pbuf *b) {
    if (b->tot_len > 2048)
        return ERR_BUF;
    struct Tx *t = tx + ti;
    if (!(t->status & 1))
        return ERR_MEM;
    pbuf_copy_partial(b, tb[ti], b->tot_len, 0);
    t->len = b->tot_len;
    t->command = 0xb;
    t->status = 0;
    barrier();
    ti = (ti + 1) % RINGS;
    REG(0x3818) = ti;
    hw.tx++;
    return ERR_OK;
}
static err_t e_init(struct netif *n) {
    n->name[0] = 'e';
    n->name[1] = '0';
    n->hostname = "aster";
    n->output = etharp_output;
    n->linkoutput = e_send;
    n->mtu = 1500;
    n->hwaddr_len = 6;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    REG(0xd8) = ~0u;
    REG(0x100) = 0;
    REG(0x400) = 0;
    REG(0) = (REG(0) | 0x40) & ~0x80000000u;
    delay(1000);
    u32 lo = REG(0x5400), hi = REG(0x5404);
    memcpy(n->hwaddr, &lo, 4);
    memcpy(n->hwaddr + 4, &hi, 2);
    REG(0x5404) = hi | 0x80000000;
    for (int i = 0; i < 128; i++)
        REG(0x5200 + i * 4) = 0;
    for (int i = 0; i < RINGS; i++) {
        rx[i].address = phys(rb[i]);
        tx[i].address = phys(tb[i]);
        tx[i].status = 1;
    }
    REG(0x2800) = phys(rx);
    REG(0x2804) = 0;
    REG(0x2808) = sizeof rx;
    REG(0x2810) = 0;
    REG(0x2818) = RINGS - 1;
    REG(0x3800) = phys(tx);
    REG(0x3804) = 0;
    REG(0x3808) = sizeof tx;
    REG(0x3810) = 0;
    REG(0x3818) = 0;
    REG(0x410) = 0x0060200a;
    REG(0x400) = 2 | 8 | (15 << 4) | (64 << 12);
    REG(0x100) = 2 | (1 << 15) | (1 << 26);
    logk("e1000 MMIO %p MAC %08x:%04x link %x\n", regs, lo, hi & 65535, REG(8));
    return ERR_OK;
}
static void status(struct netif *n) {
    if (hw.nic != 2) {
        hw.ip = hw.gw = 0;
        return;
    }
    hw.ip = ip4_addr_get_u32(netif_ip4_addr(n));
    hw.gw = ip4_addr_get_u32(netif_ip4_gw(n));
    if (!hw.ip)
        return;
    char ip[32], dns[32], buf[100];
    ip4addr_ntoa_r(netif_ip4_addr(n), ip, 32);
    ip4addr_ntoa_r(dns_getserver(0), dns, 32);
    if (!equ(dns, "0.0.0.0")) {
        text(buf, sizeof buf, "nameserver %s\noptions timeout:2 attempts:2\n", dns);
        putdata("/etc/resolv.conf", buf);
    }
    logk("[%lu ms] IPv4 %s DNS %s\n", now() / MS, ip, dns);
    wake();
}
/* STATUS.LU is physical carrier, not a DHCP lease or an Internet test. */
static void carrier(void) {
    int state = (REG(8) & 2) ? 2 : 1;
    if (hw.nic == state)
        return;
    hw.nic = state;
    logk("[%lu ms] E1000 carrier %s\n", now() / MS, state == 2 ? "up" : "down");
    if (state == 2) {
        netif_set_link_up(&iface);
        dhcp_start(&iface);
    } else {
        hw.ip = hw.gw = 0;
        netif_set_link_down(&iface);
        dhcp_stop(&iface);
        netif_set_addr(&iface, NULL, NULL, NULL);
    }
    wake();
}
void net_tick(void) {
    if (!regs)
        return;
    static u64 next_check;
    if (now() >= next_check) {
        next_check = now() + MS * 220;
        carrier();
    }
    for (int k = 0; k < RINGS; k++) {
        struct Rx *r = rx + ri;
        if (!(r->flags & 1))
            break;
        barrier();
        int len = r->len;
        if (!r->err && (r->flags & 2) && len > 13 && len <= 2048) {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);
            if (p) {
                pbuf_take(p, rb[ri], len);
                if (iface.input(p, &iface) != ERR_OK)
                    pbuf_free(p);
                hw.rx++;
            }
        }
        r->flags = 0;
        barrier();
        REG(0x2818) = ri;
        ri = (ri + 1) % RINGS;
    }
    netif_poll(&iface);
    sys_check_timeouts();
}
void net_init(void) {
    u32 dev = pci_find(0x8086, 0x100e);
    if (!dev)
        dev = pci_find(0x8086, 0x100f);
    if (!dev)
        dev = pci_find(0x8086, 0x1004);
    if (!dev) {
        logk("e1000 not present\n");
        return;
    }
    pci_set(dev, 4, 7);
    regs = ptr(pci_get(dev, 16) & ~15u);
    lwip_init();
    if (!netif_add(&iface, NULL, NULL, NULL, NULL, e_init, ethernet_input))
        panic("netif");
    netif_set_default(&iface);
    netif_set_status_callback(&iface, status);
    netif_set_up(&iface);
    carrier();
    u64 until = now() + 1350 * MS;
    while (!hw.ip && now() < until) {
        net_tick();
        delay(100);
    }
}
/* Translate application streams to the callback TCP/IP library. The network
 * stack holds packets only until their actual consumption, so TCP back-pressure
 * mirrors the reader, including when the WebProcess is busy. */
typedef struct {
    struct pbuf *p;
    u32 addr;
    u16 port, offset;
} Chunk;
typedef struct {
    struct tcp_pcb *t;
    struct udp_pcb *u;
    int state, error, fin;
    u32 addr;
    u16 port;
    u32 queued;
    unsigned head, tail;
    Chunk q[240];
} Sock;
_Static_assert(sizeof(Sock) < 4096, "socket page");
static int linuxerr(err_t err) {
    switch (err) {
        case ERR_OK: return 0;
        case ERR_RST: return ECONNRESET;
        case ERR_TIMEOUT: return ETIMEDOUT;
        case ERR_ABRT: return ECONNABORTED;
        case ERR_MEM:
        case ERR_BUF: return EAGAIN;
        case ERR_RTE: return EHOSTUNREACH;
        case ERR_USE: return EADDRINUSE;
        case ERR_INPROGRESS: return EINPROGRESS;
        case ERR_CLSD:
        case ERR_CONN: return ENOTCONN;
        default: return EIO;
    }
}
static void error_cb(void *arg, err_t err) {
    Sock *s = arg;
    if (!s)
        return;
    s->t = NULL;
    s->fin = 1;
    s->error = s->state == 1 ? ECONNREFUSED : linuxerr(err);
    s->state = -1;
    wake();
}
static err_t connected(void *arg, struct tcp_pcb *t, err_t err) {
    Sock *s = arg;
    s->state = 2;
    s->error = linuxerr(err);
    wake();
    return ERR_OK;
}
static err_t sent(void *arg, struct tcp_pcb *t, u16_t n) {
    wake();
    return ERR_OK;
}
static err_t enq(Sock *s, struct pbuf *b, u32 addr, u16 port) {
    if (s->tail - s->head >= countof(s->q))
        return ERR_MEM;
    s->q[s->tail++ % countof(s->q)] = (Chunk){b, addr, port, 0};
    s->queued += b->tot_len;
    wake();
    return ERR_OK;
}
static err_t received(void *arg, struct tcp_pcb *t, struct pbuf *p, err_t err) {
    Sock *s = arg;
    if (!p) {
        s->fin = 1;
        wake();
        return ERR_OK;
    }
    return enq(s, p, s->addr, s->port);
}
static void datagram(void *arg, struct udp_pcb *u, struct pbuf *p, const ip_addr_t *addr, u16_t port) {
    if (enq(arg, p, addr->addr, port))
        pbuf_free(p);
}
int inet_create(Desc *d) {
    if (!regs)
        return -ENETDOWN;
    Sock *s = d->aux = page();
    if (d->type == D_TCP) {
        struct tcp_pcb *t = s->t = tcp_new();
        if (!t)
            return -ENOBUFS;
        tcp_arg(t, s);
        tcp_recv(t, received);
        tcp_err(t, error_cb);
        tcp_sent(t, sent);
        tcp_nagle_disable(t);
    } else {
        s->u = udp_new();
        if (!s->u)
            return -ENOBUFS;
        udp_recv(s->u, datagram, s);
    }
    return 0;
}
void inet_close(Desc *d) {
    Sock *s = d->aux;
    if (!s)
        return;
    if (s->t) {
        struct tcp_pcb *t = s->t;
        tcp_arg(t, NULL);
        tcp_err(t, NULL);
        tcp_recv(t, NULL);
        tcp_sent(t, NULL);
        if (tcp_close(t) != ERR_OK)
            tcp_abort(t);
    }
    if (s->u)
        udp_remove(s->u);
    while (s->head != s->tail)
        pbuf_free(s->q[s->head++ % countof(s->q)].p);
    drop(s);
    d->aux = NULL;
    wake();
}
static int putaddr(void *dst, void *len, u32 ip, u16 port) {
    if (!dst || !len)
        return -EINVAL;
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = lwip_htons(port), .sin_addr.s_addr = ip};
    memcpy(dst, &a, min(*(u32 *)len, sizeof a));
    *(u32 *)len = sizeof a;
    return 0;
}
int inet_op(int op, Desc *d, void *a, u64 b, void *c, void *e) {
    Sock *s = d->aux;
    struct sockaddr_in *sa = a;
    switch (op) {
        case SYS_ioctl: *(u32 *)a = s->queued; return 0;
        case SYS_getsockopt:
            if (!c || !e || *(u32 *)e < 4)
                return -EINVAL;
            *(u32 *)e = 4;
            *(int *)c = s->error;
            s->error = 0;
            return 0;
        case SYS_setsockopt:
            if ((u64)a == IPPROTO_TCP && b == 1 && s->t && *(int *)c) {
                tcp_nagle_disable(s->t);
            }
            return 0;
        case SYS_getsockname:
            return putaddr(a, (void *)b,
                           s->t   ? s->t->local_ip.addr
                           : s->u ? s->u->local_ip.addr
                                  : hw.ip,
                           s->t   ? s->t->local_port
                           : s->u ? s->u->local_port
                                  : 0);
        case SYS_getpeername:
            if (s->state != 2)
                return -ENOTCONN;
            return putaddr(a, (void *)b, s->addr, s->port);
        case SYS_shutdown:
            if (s->t && s->state == 2) {
                int how = (u64)a;
                if (how != SHUT_RD)
                    tcp_shutdown(s->t, 0, 1);
            }
            return 0;
        case SYS_bind:
        case SYS_connect: {
            if (b < sizeof *sa || sa->sin_family != AF_INET)
                return -EINVAL;
            ip_addr_t ip = {.addr = sa->sin_addr.s_addr};
            u16 port = lwip_ntohs(sa->sin_port);
            if (op == SYS_bind) {
                if (s->u)
                    return -linuxerr(udp_bind(s->u, &ip, port));
                if (!s->t)
                    return -EINVAL;
                return -linuxerr(tcp_bind(s->t, &ip, port));
            }
            if (!hw.ip)
                return -ENETUNREACH;
            if (s->state == 2)
                return -EISCONN;
            if (s->state == 1)
                return -EALREADY;
            s->addr = ip.addr;
            s->port = port;
            if (s->u) {
                int r = udp_connect(s->u, &ip, port);
                if (!r)
                    s->state = 2;
                return -linuxerr(r);
            }
            if (!s->t)
                return -ENOTCONN;
            s->state = 1;
            int r = tcp_connect(s->t, &ip, port, connected);
            if (r) {
                s->state = 0;
                return -linuxerr(r);
            }
            if (d->flags & O_NONBLOCK)
                return -EINPROGRESS;
            u64 limit = now() + NS * 25;
            while (s->state == 1) {
                int rc = pause_until(limit);
                if (rc)
                    return rc;
            }
            return s->state == 2 ? 0 : -s->error;
        }
    }
    return -EOPNOTSUPP;
}
int inet_ready(Desc *d) {
    Sock *s = d->aux;
    int mask = s->queued ? POLLIN : 0;
    if (s->error || s->state < 0)
        mask |= POLLERR | POLLOUT;
    if (s->fin)
        mask |= POLLIN | POLLRDHUP | POLLHUP;
    if (s->u || (s->t && s->state == 2 && tcp_sndbuf(s->t) > 0))
        mask |= POLLOUT;
    return mask;
}
i64 inet_io(Desc *d, int wr, struct msghdr *m, int flags) {
    Sock *s = d->aux;
    int nb = (d->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);
    u32 total = 0;
    for (int i = 0; i < m->msg_iovlen; i++)
        total += m->msg_iov[i].iov_len;
    if (!total)
        return 0;
    if (wr && s->u) {
        if (total > 65000)
            return -EMSGSIZE;
        struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, total, PBUF_RAM);
        if (!p)
            return -ENOBUFS;
        int idx = 0;
        for (int i = 0; i < m->msg_iovlen; i++) {
            struct iovec v = m->msg_iov[i];
            memcpy(p->payload + idx, v.iov_base, v.iov_len);
            idx += v.iov_len;
        }
        struct sockaddr_in *sa = m->msg_name;
        int rc;
        if (sa && m->msg_namelen >= sizeof *sa) {
            ip_addr_t addr = {.addr = sa->sin_addr.s_addr};
            rc = udp_sendto(s->u, p, &addr, lwip_ntohs(sa->sin_port));
        } else
            rc = udp_send(s->u, p);
        pbuf_free(p);
        return rc ? -linuxerr(rc) : (i64)total;
    }
    if (wr) {
        for (;;) {
            if (!s->t || s->state != 2)
                return -(s->error ?: EPIPE);
            int done = 0;
            for (int i = 0; i < m->msg_iovlen; i++) {
                struct iovec v = m->msg_iov[i];
                u16 n = min(v.iov_len, tcp_sndbuf(s->t));
                if (n && tcp_write(s->t, v.iov_base, n, TCP_WRITE_FLAG_COPY))
                    break;
                done += n;
                if (n != v.iov_len)
                    break;
            }
            tcp_output(s->t);
            if (done)
                return done;
            if (nb)
                return -EAGAIN;
            if (pause_until(MAXTIME))
                return -EINTR;
        }
    }
    while (s->head == s->tail) {
        if (s->error)
            return -s->error;
        if (s->fin)
            return 0;
        if (nb)
            return -EAGAIN;
        if (pause_until(MAXTIME))
            return -EINTR;
    }
    m->msg_flags = 0;
    m->msg_controllen = 0;
    int done = 0, idx = 0, skip = 0;
    unsigned head = s->head;
    while (head != s->tail && idx < m->msg_iovlen) {
        Chunk *h = &s->q[head % countof(s->q)];
        u16 avail = h->p->tot_len - h->offset;
        int took = 0;
        if (!done && m->msg_name)
            putaddr(m->msg_name, &m->msg_namelen, h->addr, h->port);
        while (took < avail && idx < m->msg_iovlen) {
            struct iovec v = m->msg_iov[idx];
            u16 n = min(avail - took, v.iov_len - skip);
            if (n)
                pbuf_copy_partial(h->p, v.iov_base + skip, n, h->offset + took);
            skip += n;
            took += n;
            if (skip == v.iov_len)
                idx++, skip = 0;
        }
        if (s->u && took < avail)
            m->msg_flags |= MSG_TRUNC;
        done += took;
        if (!(flags & MSG_PEEK)) {
            s->queued -= s->u ? avail : took;
            h->offset += took;
            if (s->t)
                tcp_recved(s->t, took);
            if (took == avail || s->u) {
                pbuf_free(h->p);
                s->head++;
            }
        }
        head++;
        if (s->u)
            break;
    }
    return done;
}
