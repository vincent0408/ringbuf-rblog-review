#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

#include <NuDaemon.h>

#include <RBLogWriter.h>

volatile sig_atomic_t isAlive = true;

static void sig(int sig, void *argu) {
    (void)argu;
    /* Signal context: only set flags. RBWriterStop() joins a thread and is
     * not async-signal-safe, so main() calls it after the loop. */
    switch (sig) {
        case SIGTERM:
        case SIGQUIT:
        case SIGKILL:
        case SIGINT:
            isAlive = false;
            NuDaemonStop();
            break;
        default:
            break;
    }
}

static void usage(char *processName) {
    /* print help here. */
    printf("Usage: %s -s <shmPath> -l <logPath>\n", processName);
    printf("-s, --shmPath           shared memory full path.\n");
    printf("-l, --logPath           record log file folder path.\n");
    printf("-i, --flushInterval     the polling time to check buffer has data, microsecond.\n");
    printf("-f, --flush             flush log one by one.\n");
    printf("-d, --daemon            process will run as daemon.\n");
}

int main(int argc, char **argv) {
    bool flushOneByOne = false;
    bool isDaemon = false;
    int rc = 0;
    int idx = 0;
    int flushInterval = 0;
    char *shmPath = NULL;
    char *logPath = NULL;
    char *arg = NULL;

    RBLogWriter_t *writer = NULL;
    for (idx = 0; idx < argc; idx++) {
        arg = *(argv + idx);

        if (!strcmp(arg, "-s") || !strcmp(arg, "--shmPath")) {
            idx++;
            shmPath = *(argv + idx);
        } else if (!strcmp(arg, "-l") || !strcmp(arg, "--logPath")) {
            idx++;
            logPath = *(argv + idx);
        } else if (!strcmp(arg, "-i") || !strcmp(arg, "--flushInterval")) {
            idx++;
            flushInterval = (int)strtol(*(argv + idx), NULL, 10);
        } else if (!strcmp(arg, "-f") || !strcmp(arg, "--flush")) {
            flushOneByOne = true;
        } else if (!strcmp(arg, "-d") || !strcmp(arg, "--daemon")) {
            isDaemon = true;
        } else if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            usage(*argv);
            return EXIT_SUCCESS;
        }
    }

    if (!shmPath || !logPath) {
        usage(*argv);
        return EXIT_FAILURE;
    }
    if (flushInterval <= 0) {
        flushInterval = 100;
    }
    if (isDaemon) {
        NuDaemonStart();
    }

//    if (getpriority(PRIO_PROCESS, 0) < 5) {
//        if (setpriority(PRIO_PROCESS, 0, 5) < 0) {
//            fprintf(stderr, "Set nice fail cause %s\n", strerror(errno));
//        }
//    }

    rc = RBWriterOpen(&writer, shmPath, logPath);
    if (rc < 0) {
        printf("open fail (%d)\n", rc);
        return EXIT_FAILURE;
    }
    NuDaemonDenyAllSignal();
    NuDaemonAllowSignal(SIGKILL);
    NuDaemonAllowSignal(SIGQUIT);
    NuDaemonAllowSignal(SIGTERM);
    NuDaemonAllowSignal(SIGINT);

    NuDaemonSetOnSignalCB((NuDaemonOnSignal_Fn) &sig, writer);
    if (flushOneByOne) {
        RBWriterFlushOneByOne(writer);
    }

    if (RBWriterStart(writer, flushInterval) < 0) {
        printf("start fail\n");
        RBWriterClose(writer);
        return EXIT_FAILURE;
    }
    while (isAlive) {
        sleep(1);
    }
    RBWriterStop(writer);   /* drains everything still in the ring */
    RBWriterClose(writer);

    return EXIT_SUCCESS;
}
