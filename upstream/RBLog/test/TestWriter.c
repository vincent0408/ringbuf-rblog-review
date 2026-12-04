#include <stdio.h>
#include <stdlib.h>

#include <NuDaemon.h>

#include <RBLogWriter.h>

#include "TestUtil.h"

#define CALL_THREAD 0
volatile bool isAlive = true;

static void _sig(int sig, void *argu) {
    RBLogWriter_t *writer = (RBLogWriter_t *)argu;

    switch (sig) {
        case SIGTERM:
        case SIGQUIT:
        case SIGKILL:
        case SIGINT:
            isAlive = false;
            RBWriterStop(writer);
            break;
        default:
            break;
    }
}

int main(int argc, char **argv) {
    int rc = 0;

    RBLogWriter_t *writer = NULL;
    rc = RBWriterOpen(&writer, ShmPath, LogPath);
    if (rc < 0) {
        printf("open fail (%d)\n", rc);
        return EXIT_FAILURE;
    }

    NuDaemonDenyAllSignal();
    NuDaemonAllowSignal(SIGKILL);
    NuDaemonAllowSignal(SIGQUIT);
    NuDaemonAllowSignal(SIGTERM);
    NuDaemonAllowSignal(SIGINT);

    NuDaemonSetOnSignalCB((NuDaemonOnSignal_Fn) &_sig, writer);

#if CALL_THREAD
    RBWriterStart(writer, 100);
    while (isAlive) {
        sleep(1);
    }
#else
    while (isAlive) {
        RBWriterTryWrite(writer);
        usleep(10);
    }
#endif

    RBWriterClose(writer);

    return EXIT_SUCCESS;
}
