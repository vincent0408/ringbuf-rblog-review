// C3: r->fd lives in the SHARED header. A child that attaches after the parent writes
// its own fd number there; the parent's Del_*() then closes that number in the parent,
// which here is the parent's unrelated "log file". The parent's real ring fd leaks.
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "RingBuf_public.h"
int main(int c, char **v) {
    if (c < 2) { fprintf(stderr, "usage: %s <shm file>\n", v[0]); return 2; }
    SpscRingBuf_t *cr;
    if (Get_SpscRingBuf_e(&cr, 8, 64, v[1], MAP_SHM | MAP_NEW, MAP_SHARED) != RINGBUF_SUCCESS) return 2;
    Del_SpscRingBuf(cr);
    int A = dup(0); close(A);                  /* the fd number Attach is about to get */
    SpscRingBuf_t *p = Attach_SpscRingBuf(v[1]);   /* parent ring fd == A */
    int logfd = open("/dev/null", O_WRONLY);        /* parent's log file == B */
    pid_t pid = fork();
    if (!pid) {                                     /* child: different fd table */
        close(logfd); close(A);
        int d = open("/dev/null", O_RDONLY); (void)d;   /* takes A */
        Attach_SpscRingBuf(v[1]);                   /* child's ring fd == B -> stored in shared header */
        _exit(0);
    }
    waitpid(pid, 0, 0);
    printf("parent: ring fd=%d, log fd=%d\n", A, logfd);
    printf("log fd valid before Del_SpscRingBuf: %s\n", fcntl(logfd, F_GETFD) != -1 ? "yes" : "no");
    Del_SpscRingBuf(p);
    int logok = fcntl(logfd, F_GETFD) != -1, leak = fcntl(A, F_GETFD) != -1;
    printf("log fd valid after  Del_SpscRingBuf: %s\n", logok ? "yes" : "NO - RingBuf closed the parent's log file");
    printf("parent's own ring fd still open (leaked): %s\n", leak ? "yes" : "no");
    printf("RESULT: %s\n", (!logok && leak) ? "BUG REPRODUCED" : "not reproduced");
    return 0;
}
