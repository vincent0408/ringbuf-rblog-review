#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>

#include <NuCommon.h>
#include <NuThread.h>
#include <NuUtil.h>

#include <NuMcstClnt.h>


struct _NuMcstClnt_t {
    volatile bool isAlive;
    int fd;
    int port;

    NuThread_t thdHdlr;
    char bindIP[16];
    char bindPort[12];
    char groupIP[16];

    NuMCLog mcErrFn;
    NuMCStatusCb mcConnectFn;
    NuMCStatusCb mcDisconnectFn;
    void *hookArgu;
};

static void _onErr(NuMcstClnt_t *mc, const char *fmt, ...) {
    va_list arguList;
    va_start(arguList, fmt);
    if (mc->mcErrFn) {
        mc->mcErrFn(mc, mc->hookArgu, fmt, arguList);
    }
    va_end(arguList);
}

NU_ATTR_INLINE
static inline VOID_PTR _connect(NuMcstClnt_t *mc) {
    int rc = NU_FAIL;
    int fd = -1;
    int flag = 0;
    struct ip_mreq  mReq;
    struct addrinfo hint;
    struct addrinfo *bindResult = NULL;
    struct addrinfo *addr = NULL;

    do {
        /* sleep 1 sec for other work ready and avoid busy bind. */
        sleep(1);
        /* close fd at begin to avoid goto label. */
        if ((fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
            continue;
        }

        flag = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag));

        /* Bind scope. */
        memset(&hint, 0, sizeof(hint));
        hint.ai_family = AF_INET;
        hint.ai_socktype = SOCK_DGRAM;
        hint.ai_flags = AI_PASSIVE;

        if ((flag = getaddrinfo(mc->groupIP, mc->bindPort, &hint, &bindResult)) != 0) {
            _onErr(mc, "getaddrinfo for bind(%s)[%s]\n", gai_strerror(flag), mc->groupIP);
            goto EXIT;
        }

        addr = bindResult;
        while (addr != NULL) {
            if (bind(fd, addr->ai_addr, addr->ai_addrlen) == 0) {
                break;
            }

            addr = addr->ai_next;
        }

        if (!addr) {
            _onErr(mc, "bind(%s)\n", strerror(errno));
            goto EXIT;
        }

        flag = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flag | O_NONBLOCK);

        /* Set register info to receive multicast. */
        memset(&mReq, 0, sizeof(struct ip_mreq));
        mReq.imr_multiaddr.s_addr = inet_addr(mc->groupIP);
        mReq.imr_interface.s_addr = inet_addr(mc->bindIP);

        if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mReq, sizeof(struct ip_mreq)) < 0) {
            _onErr(mc, "setsockopt IP_ADD_MEMBERSHIP(%s)\n", strerror(errno));
            goto EXIT;
        }

        /* Disable MULTICAST_ALL, avoid receive duplicate message when regist
         * same group from different devices. */
        flag = 0;
        if ((setsockopt(fd, IPPROTO_IP, IP_MULTICAST_ALL, (void*) &flag, sizeof(flag))) < 0) {
            _onErr(mc, "setsockopt IP_MULTICAST_ALL(%s)\n", strerror(errno));
            goto EXIT;
        }

        /* All done. */
        rc = NU_OK;
        mc->fd = fd;
EXIT:
        if (bindResult != NULL) {
            freeaddrinfo(bindResult);
            bindResult = NULL;
        }

        if (rc != NU_OK) {
            if (fd > 0) {
                close(fd);
                fd = -1;
            }
        }
    } while (rc != NU_OK && mc->isAlive == true);

    if (rc == NU_OK && mc->mcConnectFn) {
        mc->mcConnectFn(mc, mc->hookArgu);
    }
    mc->thdHdlr = 0;
    NuThdReturn();
    return NULL;
}

void NuMCRegDataArrive(NuMcstClnt_t *mc, NuMCStatusCb dataArriveFn) {
    int fd = mc->fd;
    fd_set set;
    int max;
    int nreq;
    struct timeval tv;

    while (mc->isAlive == true) {
        FD_ZERO(&set);
        FD_SET(fd, &set);
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        max = fd;
        nreq = select(max + 1, &set, NULL, NULL, &tv);

        if (nreq < 0) {
            if (errno == EINTR) {
                continue;
            }
            _onErr(mc, "Get select error [fd=%d|error=%s]\n", mc->fd, strerror(errno));
            break;
        } else if (nreq == 0) {
            continue;
        }

        if (!FD_ISSET(fd, &set)) {
            /* Wakeup when timeout. */
            continue;
        }
        dataArriveFn(mc, mc->hookArgu);
    }
}

int NuMCNew(NuMcstClnt_t **pMC) {
    NuMcstClnt_t *mc = (NuMcstClnt_t *)malloc(sizeof(NuMcstClnt_t));

    if (!mc) {
        return NU_MALLOC_FAIL;
    }
    memset(mc, '\0', sizeof(NuMcstClnt_t));
    mc->isAlive = false;

    *pMC = mc;

    mc->fd = -1;
    return NU_OK;
}

void NuMCFree(NuMcstClnt_t *mc) {
    if (!mc) {
        return;
    }

    NuMCDisconnect(mc);

    free(mc);
}

int NuMCGetFD(NuMcstClnt_t *mc) {
    if (!mc) {
        return -1;
    }
    return mc->fd;
}

void NuMCSetArgu(NuMcstClnt_t *mc, void *hookArgu) {
    mc->hookArgu = hookArgu;
}

void NuMCSetOnConnect(NuMcstClnt_t *mc, NuMCStatusCb connectFn) {
    mc->mcConnectFn = connectFn;
}

void NuMCSetOnDisconnect(NuMcstClnt_t *mc, NuMCStatusCb disconnectFn) {
    mc->mcDisconnectFn = disconnectFn;
}

void NuMCSetOnErr(NuMcstClnt_t *mc, NuMCLog errFn) {
    mc->mcErrFn = errFn;
}

int NuMCConnect(NuMcstClnt_t *mc, const char *bindIP, const int bindPort, const char *groupIP) {
    if (!mc) {
        return NU_NOT_EXIST;
    }
    if (mc->isAlive) {
        return NU_DUPLICATE;
    }
    if (mc->thdHdlr) {
        return NU_DUPLICATE;
    }

    mc->isAlive = true;

    strncpy(mc->bindIP, bindIP, sizeof(mc->bindIP) - 1);
    strncpy(mc->groupIP, groupIP, sizeof(mc->groupIP) - 1);
    mc->port = bindPort;
    snprintf(mc->bindPort, sizeof(mc->bindPort), "%d", mc->port);

    NuThdCreate((NuThdFn) &_connect, (void *)mc, &(mc->thdHdlr));
    return NU_OK;
}

void NuMCDisconnect(NuMcstClnt_t *mc) {
    if (!mc) {
        return;
    }
    if (mc->thdHdlr) {
        mc->isAlive = false;
        NuThdJoin(mc->thdHdlr);
    } else {
        mc->isAlive = false;
    }

    if (mc->fd > 0) {
        if (mc->mcDisconnectFn) {
            mc->mcDisconnectFn(mc, mc->hookArgu);
        }
        close(mc->fd);
        mc->fd = -1;
    }
}
