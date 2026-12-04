#include <stdio.h>
#include <stdlib.h>

#include <NuDaemon.h>

#include <RBLog.h>

#include "TestUtil.h"

volatile bool isAlive = true;

static void _implLogV(RBLog_t *log, int type, const char *format, ...) {
    va_list arguList;
    va_start(arguList, format);
    switch (type) {
        case 0:
            RBDebugV(log, format, arguList);
            break;
        case 1:
            RBLogV(log, format, arguList);
            break;
        case 2:
            RBErrV(log, format, arguList);
            break;
        default:
            RBLogV(log, format, arguList);
            break;
    }

    va_end(arguList);
}

static void _doLogV(RBLog_t *log) {
    int x = rand() % 3;
    int y = rand();

    _implLogV(log, x, "Test [%d|%d]\n", x, y);
}

static void _doLog(RBLog_t *log) {
    int y = rand();
    switch (rand() % 3) {
        case 0:
            RBDebug(log, "TestDebug %d\n", y);
            break;
        case 1:
            RBLog(log, "TestLog %d\n", y);
            break;
        case 2:
            RBErr(log, "TestErr %d\n", y);
            break;
        default:
            RBErr(log, "TestErr(default) %d\n", y);
            break;
    }
}

static void _sig(int sig, void *argu) {
    switch (sig) {
        case SIGTERM:
        case SIGQUIT:
        case SIGKILL:
        case SIGINT:
            isAlive = false;
            break;
        default:
            break;
    }
}

int main(int argc, char **argv) {
    int rc = 0;
    RBLog_t *log= NULL;
    char *logName = "Test1";
    if (argc > 1) {
        logName = *(argv + 1);
    }

    rc = RBLogOpen(&log, MaxLogLen, ShmPath, logName);
    if (rc < 0) {
        printf("open fail (%d)\n", rc);
        return EXIT_FAILURE;
    }
    RBLogEnableDebug(log);

    NuDaemonDenyAllSignal();
    NuDaemonAllowSignal(SIGKILL);
    NuDaemonAllowSignal(SIGQUIT);
    NuDaemonAllowSignal(SIGTERM);
    NuDaemonAllowSignal(SIGINT);

    NuDaemonSetOnSignalCB((NuDaemonOnSignal_Fn) &_sig, log);
    srand(time(NULL));

    for (int idx = 0; idx < 60000; idx++) {
        _doLog(log);
        _doLogV(log);
    //usleep(rand() % 100);
    //usleep(0);
    }

    RBLogClose(log);

    return EXIT_SUCCESS;
}
