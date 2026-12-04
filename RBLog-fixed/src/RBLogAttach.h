#ifndef _RBLOGATTACH_H
#define _RBLOGATTACH_H

/*
 * Safe attach / detach of an MPSC RingBuf created by RBcreator.
 *
 * Works around RingBuf v1 problems (see the review report):
 *  - Attach_MpscRingBuf() opens with O_CREAT, so a missing file is created empty
 *    and reading its header raises SIGBUS. We stat the file first.
 *  - Attach stores this process's fd in the *shared* header, and Del_MpscRingBuf()
 *    closes whatever fd is stored there, which may belong to another process's
 *    attach. We remember our own fd and munmap/close ourselves.
 *  - There is no public getter for the slot size, so we read it from the header.
 *
 * Remove this file once RingBuf exposes a safe Attach/Detach and ObjSize_*().
 */

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <RingBuf_private.h>

static inline MpscRingBuf_t *rbSafeAttach(const char *shmPath, int *outFd, size_t *outLen, size_t *outObjSize) {
    struct stat st;
    if (!shmPath || stat(shmPath, &st) != 0 || (size_t)st.st_size < sizeof(RingBuf_t)) {
        return NULL;
    }
    MpscRingBuf_t *rb = Attach_MpscRingBuf(shmPath);
    if (!rb) {
        return NULL;
    }
    RingBuf_t *r = (RingBuf_t *)rb;
    if ((size_t)st.st_size != r->totalSize_ || r->objNum_ < 2 || (r->objNum_ & (r->objNum_ - 1))) {
        /* not an MPSC RingBuf of the advertised size */
        munmap(rb, r->totalSize_ ? r->totalSize_ : sizeof(RingBuf_t));
        return NULL;
    }
    *outFd = r->fd; /* ours: Attach has just written it */
    *outLen = r->totalSize_;
    *outObjSize = r->objSize_;
    return rb;
}

static inline void rbSafeDetach(MpscRingBuf_t *rb, int fd, size_t len) {
    if (rb) {
        munmap(rb, len);
    }
    if (fd >= 0) {
        close(fd);
    }
}

#endif /* _RBLOGATTACH_H */
