//#include <errno.h>
//#include <stdio.h>
//#include <stdlib.h>
//#include <string.h>

#include <NuUtil.h>

#include <RBLogUtil.h>

static void usage(char *processName) {
    /* print help here. */
    printf("Usage: %s -l <msgLen>\n", processName);
    printf("-l, --msgLen            max log message len.\n");
}

int main(int argc, char **argv) {
    int idx = 0;
    int msgLen = 0;
    int bufLen = 0;
    char *arg = NULL;
    char *endPtr = NULL;

    for (idx = 0; idx < argc; idx++) {
        arg = *(argv + idx);

        if (!strcmp(arg, "-l") || !strcmp(arg, "--msgLen")) {
            idx++;
            msgLen = strtol(*(argv + idx), &endPtr, 10);
        } else if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            usage(*argv);
            return EXIT_SUCCESS;
        }
    }

    if (msgLen <= 0) {
        usage(*argv);
        return EXIT_FAILURE;
    }
    bufLen = NU_RALIGN(sizeof(RBLogBuf_t) - sizeof(char) + msgLen, 64);

    printf("%d", bufLen);

    return EXIT_SUCCESS;
}
