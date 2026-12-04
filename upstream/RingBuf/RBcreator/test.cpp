#include <iostream>

#include <sys/wait.h>
#include <unistd.h>

#include "RingBuf_public.h"

#define LOOP 10

int main(int argc, char *argv[])
{
    if (argc < 2) {
        std::cout << "Usage: " << argv[0] << " <shm_path>" << std::endl;
        return -1;
    }

    std::string shmPath = argv[1];
    int pid = fork();
    if (pid == 0) {
        SpscRingBuf_t *r = Attach_SpscRingBuf(shmPath.c_str());
        char tmp[10] = {};
        int rc = {};
        for (int i = 0; i < LOOP; ++i) {
            rc = Pop_SpscRingBuf(r, tmp, sizeof(tmp));
            if (rc < 0) {
                std::cout << RingBuf_strerror(rc) << std::endl;
            } else {
                std::cout << tmp << std::endl;
            }
        }
        Del_SpscRingBuf(r);
        _exit(0);
    } else {
        SpscRingBuf_t *r = Attach_SpscRingBuf(shmPath.c_str());
        int rc = {};
        for (int i = 0; i < LOOP; ++i) {
            rc = Push_SpscRingBuf(r, (void *) "hello", 5);
            if (rc < 0) {
                std::cout << RingBuf_strerror(rc) << std::endl;
            }
        }
        Del_SpscRingBuf(r);
        wait(nullptr);
    }
    return 0;
};
