#include "core.h"
/* Single CPU, not pre-empted in syscalls. Byte range locks belong to a
 * process. Replacing part of a lock is transacted against a shadow table.
 * Blocking conflicts return EAGAIN: never report a lock we didn't grant. */
typedef struct {
    Node *file;
    int pid, type;
    i64 left, right;
} Range;
static Range list[512], proposed[512];
static int count;
static int append(int *n, Range r) {
    if (*n >= 512)
        return -ENOLCK;
    proposed[(*n)++] = r;
    return 0;
}
void release_locks(Node *file, int pid) {
    int j = 0;
    for (int i = 0; i < count; i++)
        if (list[i].file != file || list[i].pid != pid)
            list[j++] = list[i];
    count = j;
}
int file_range(Desc *d, int op, struct flock *l) {
    if (d->type != D_FILE || !d->file)
        return -EBADF;
    if (!USER_OK(l, sizeof *l))
        return -EFAULT;
    int type = l->l_type;
    if (type != F_UNLCK && type != F_RDLCK && type != F_WRLCK)
        return -EINVAL;
    if (op != F_GETLK && ((type == F_WRLCK && (d->flags & O_ACCMODE) == O_RDONLY) ||
                          (type == F_RDLCK && (d->flags & O_ACCMODE) == O_WRONLY)))
        return -EBADF;
    i64 base = l->l_whence == SEEK_SET   ? 0
               : l->l_whence == SEEK_CUR ? d->pos
               : l->l_whence == SEEK_END ? (i64)d->file->len
                                         : -1;
    i64 a, b = INT64_MAX;
    if (base < 0 || __builtin_add_overflow(base, l->l_start, &a) || a < 0)
        return -EINVAL;
    if (l->l_len) {
        if (__builtin_add_overflow(a, l->l_len, &b) || b < 0)
            return -EINVAL;
        if (b < a) {
            i64 tmp = b;
            b = a;
            a = tmp;
        }
    }
    if (a >= b)
        return -EOVERFLOW;
    int n = 0;
    for (int i = 0; i < count; i++) {
        Range r = list[i];
        if (r.file == d->file && a < r.right && b > r.left) {
            if (r.pid != P->pid && type != F_UNLCK && (type == F_WRLCK || r.type == F_WRLCK)) {
                if (op != F_GETLK)
                    return -EAGAIN;
                *l = (struct flock){.l_type = r.type,
                                    .l_whence = SEEK_SET,
                                    .l_start = r.left,
                                    .l_len = r.right == INT64_MAX ? 0 : r.right - r.left,
                                    .l_pid = r.pid};
                return 0;
            }
            if (r.pid == P->pid && op != F_GETLK) {
                if (r.left < a) {
                    Range x = r;
                    x.right = a;
                    if (append(&n, x))
                        return -ENOLCK;
                }
                if (r.right > b) {
                    r.left = b;
                    if (append(&n, r))
                        return -ENOLCK;
                }
                continue;
            }
        }
        if (op != F_GETLK && append(&n, r))
            return -ENOLCK;
    }
    if (op == F_GETLK) {
        l->l_type = F_UNLCK;
        return 0;
    }
    if (type != F_UNLCK && append(&n, (Range){d->file, P->pid, type, a, b}))
        return -ENOLCK;
    memcpy(list, proposed, n * sizeof(Range));
    count = n;
    return 0;
}
