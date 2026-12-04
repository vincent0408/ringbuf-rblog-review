#include <error.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/types.h>
#include <sys/socket.h>


#include <NuCommon.h>
#include <NuDaemon.h>
#include <NuMcstClnt.h>

#define USE_SELECT


volatile bool isConnected = false;
volatile bool isAlive = true;

static void hexDump(void *addr, int len) {
    int i;
    unsigned char buff[17];
    unsigned char *pc = (unsigned char*)addr;

    // Process every byte in the data.
    for (i = 0; i < len; i++) {
        // Multiple of 16 means new line (with line offset).

        if ((i % 16) == 0) {
            // Just don't print ASCII for the zeroth line.
            if (i != 0)
                printf ("  %s\n", buff);

            // Output the offset.
            printf ("  %04x ", i);
        }

        // Now the hex code for the specific character.
        printf (" %02x", pc[i]);

        // And store a printable ASCII character for later.
        if ((pc[i] < 0x20) || (pc[i] > 0x7e))
            buff[i % 16] = '.';
        else
            buff[i % 16] = pc[i];
        buff[(i % 16) + 1] = '\0';
    }

    // Pad out last line if not exactly 16 characters.
    while ((i % 16) != 0) {
        printf ("   ");
        i++;
    }

    // And print the final ASCII bit.
    printf ("  %s\n", buff);
}

static void _sig(int sig, void *argu) {
    NuMcstClnt_t *mc = (NuMcstClnt_t *)argu;

    switch (sig) {
        case SIGTERM:
        case SIGQUIT:
        case SIGKILL:
        case SIGINT:
            isAlive = false;
            NuMCDisconnect(mc);
            break;
        default:
            break;
    }
}

static void _mcErr(NuMcstClnt_t *mc, void *hookArgu, const char *fmt, va_list arguList) {
    fprintf(stderr, fmt, arguList);
}

static void _connected(NuMcstClnt_t *mc, void *hookArgu) {
    printf("OnConnect...\n");
    isConnected = true;
    return;
}

static void _disconnected(NuMcstClnt_t *mc, void *hookArgu) {
    printf("OnDisconnect...\n");
    isConnected = false;
    return;
}

static void _recv(NuMcstClnt_t *mc, void *hookArgu) {
    ssize_t bufLen = 0;
    char buf[1024] = "\0";
    int fd = NuMCGetFD(mc);

    bufLen = recv(fd, buf, sizeof(buf) - 1, MSG_DONTWAIT);
    if (bufLen == 0) {
        return;
    } else if (bufLen < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        }
        fprintf(stderr, "Get [fd=%d|error=%s]\n", fd, strerror(errno));
        return;
    }
    *(buf + bufLen) = '\0';
    hexDump(buf, bufLen);
    printf("\n==========================================================\n");
    return;
}

static void _usage(char *exe) {
    printf("Usage: %s --Bind <IP> --Port <Port> --Group <MemberIP> \n\n", exe);
}

int main(int argc, char **argv) {
    int idx = 0;
    int bindPort = 0;
    const char *argu = NULL;
    const char *bindIP = NULL;
    const char *groupIP = NULL;
    NuMcstClnt_t *mc = NULL;

    for (idx = 1; idx < argc; idx++) {
        argu = argv[idx];
        if (!strcmp("--Bind", argu)) {
            bindIP = argv[++idx];
        } else if (!strcmp("--Group", argu)) {
            groupIP = argv[++idx];
        } else if (!strcmp("--Port", argu)) {
            bindPort = (int)strtol(argv[++idx], NULL, 10);
        }
    }

    if (bindIP == NULL || groupIP == NULL || bindPort == 0) {
        _usage(argv[0]);
        return EXIT_FAILURE;
    }

    if (NuMCNew(&mc) != NU_OK) {
        fprintf(stderr, "Init fail!");
        return EXIT_FAILURE;
    }

    NuDaemonDenyAllSignal();
    NuDaemonAllowSignal(SIGKILL);
    NuDaemonAllowSignal(SIGQUIT);
    NuDaemonAllowSignal(SIGTERM);
    NuDaemonAllowSignal(SIGINT);

    NuDaemonSetOnSignalCB((NuDaemonOnSignal_Fn) &_sig, mc);

    NuMCSetOnConnect(mc, (NuMCStatusCb) &_connected);
    NuMCSetOnDisconnect(mc, (NuMCStatusCb) &_disconnected);
    NuMCSetOnErr(mc, (NuMCLog) &_mcErr);

    NuMCConnect(mc, bindIP, bindPort, groupIP);
    do {
        sleep(1);
    } while (!isConnected);

#ifdef USE_SELECT
    NuMCRegDataArrive(mc, (NuMCStatusCb) &_recv);
#else
    while (isAlive) {
        _recv(mc, NULL);
    }
#endif

    sleep(1);
    NuMCFree(mc);

    return EXIT_SUCCESS;
}
