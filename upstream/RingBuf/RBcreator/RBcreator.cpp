#include <sys/mman.h>
#include <iostream>
#include <sstream>
#include <string>

#include "RingBuf_public.h"

struct InputArgs
{
    std::string BufType;
    std::string ObjNum;
    std::string ObjSize;
    std::string shmPath;
    std::string prot;
    std::string flag;
};

static int parse_prot(const std::string &str, int &out)
{
    out = MAP_SHM | MAP_NEW;
    if (str.empty()) {
        return 0;
    }
    std::istringstream ss(str);
    std::string token;
    while (std::getline(ss, token, '|')) {
        if (token == "MAP_SHM" || token == "MAP_NEW") {
            // already included in default, accepted
        } else {
            std::cerr << "Error: invalid prot token: " << token << " (only MAP_SHM and MAP_NEW are allowed)"
                      << std::endl;
            return 1;
        }
    }
    return 0;
}

static int parse_flag(const std::string &str, int &out)
{
    out = MAP_SHARED;
    if (str.empty()) {
        return 0;
    }
    std::istringstream ss(str);
    std::string token;
    while (std::getline(ss, token, '|')) {
        if (token == "MAP_SHARED") {
            out |= MAP_SHARED;
        } else if (token == "MAP_PRIVATE") {
            out |= MAP_PRIVATE;
#ifdef MAP_HUGETLB
        } else if (token == "MAP_HUGETLB") {
            out |= MAP_HUGETLB;
#endif
#ifdef MAP_POPULATE
        } else if (token == "MAP_POPULATE") {
            out |= MAP_POPULATE;
#endif
#ifdef MAP_HUGE_2MB
        } else if (token == "MAP_HUGE_2MB") {
            out |= MAP_HUGE_2MB;
#endif
#ifdef MAP_HUGE_1GB
        } else if (token == "MAP_HUGE_1GB") {
            out |= MAP_HUGE_1GB;
#endif
        } else {
            std::cerr << "Error: unknown flag token: " << token << std::endl;
            return 1;
        }
    }
    return 0;
}

static void print_usage(const char *prog)
{
    std::cerr
        << "Usage:" << "\n"
        << "  " << prog << " --BufType <type> --ObjNum <num> --ObjSize <size> --shmPath <path>"
        << " [--prot <prot>] [--flag <flag>]" << "\n"
        << "\n"
        << "Create a ring buffer backed by shared memory." << "\n"
        << "\n"
        << "Required arguments:" << "\n"
        << "  --BufType <type>   Ring buffer type. One of:" << "\n"
        << "                       SPSC    - Single Producer, Single Consumer (lock-free)" << "\n"
        << "                       MPSC    - Multi Producer, Single Consumer  (lock-free)" << "\n"
        << "                       MPMC    - Multi Producer, Multi Consumer   (lock-free)" << "\n"
        << "                       BLOCKED - Multi Producer, Multi Consumer   (blocking, mutex-based)" << "\n"
        << "  --ObjNum  <num>    Number of objects (slots) in the ring buffer." << "\n"
        << "                     Must be a power of 2 and >= 2 (e.g. 2, 4, 8, 16, ...)" << "\n"
        << "  --ObjSize <size>   Size in bytes of each object." << "\n"
        << "                     Internally aligned up to cache-line size." << "\n"
        << "  --shmPath <path>   File path for the shared memory backing file." << "\n"
        << "\n"
        << "Optional arguments:" << "\n"
        << "  --prot <prot>      Mapping protection type (pipe-delimited tokens)." << "\n"
        << "                     Only MAP_SHM and MAP_NEW are valid." << "\n"
        << "                     Default: MAP_SHM|MAP_NEW" << "\n"
        << "  --flag <flag>      mmap flags (pipe-delimited tokens). Accepted values:" << "\n"
        << "                       MAP_SHARED, MAP_PRIVATE, MAP_HUGETLB," << "\n"
        << "                       MAP_POPULATE, MAP_HUGE_2MB, MAP_HUGE_1GB" << "\n"
        << "                     Default: MAP_SHARED" << "\n"
        << "  --help, -h         Show this help message and exit." << "\n"
        << "\n"
        << "NUMA note:" << "\n"
        << "  If bindcore is what you intended, this program should be bound to the" << "\n"
        << "  same core as the producer (writes faster) or consumer (reads faster)" << "\n"
        << "  so that the shared memory will be allocated on the same NUMA node." << "\n"
        << "\n"
        << "Examples:" << "\n"
        << "  " << prog << " --BufType SPSC --ObjNum 1024 --ObjSize 64 --shmPath /tmp/rb_spsc" << "\n"
        << "  " << prog << " --BufType MPMC --ObjNum 256 --ObjSize 128 --shmPath /tmp/rb_mpmc \\" << "\n"
        << "      --flag MAP_SHARED|MAP_HUGETLB|MAP_HUGE_2MB" << "\n"
        << "  taskset -c 0 " << prog << " --BufType MPSC --ObjNum 512 --ObjSize 32 --shmPath /dev/shm/rb" << "\n"
        << std::endl;
}

int main(int argc, char *argv[])
{
    InputArgs inputArgs = {};
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--help" || std::string(argv[i]) == "-h") {
            print_usage(argv[0]);
            return 0;
        } else if (std::string(argv[i]) == "--BufType") {
            inputArgs.BufType = argv[++i];
        } else if (std::string(argv[i]) == "--ObjNum") {
            inputArgs.ObjNum = argv[++i];
        } else if (std::string(argv[i]) == "--ObjSize") {
            inputArgs.ObjSize = argv[++i];
        } else if (std::string(argv[i]) == "--shmPath") {
            inputArgs.shmPath = argv[++i];
        } else if (std::string(argv[i]) == "--prot") {
            inputArgs.prot = argv[++i];
        } else if (std::string(argv[i]) == "--flag") {
            inputArgs.flag = argv[++i];
        }
    }
    if (inputArgs.BufType.empty() || inputArgs.ObjNum.empty() || inputArgs.ObjSize.empty() ||
        inputArgs.shmPath.empty()) {
        print_usage(argv[0]);
        return 1;
    }

    size_t ObjNum = std::stoul(inputArgs.ObjNum);
    size_t ObjSize = std::stoul(inputArgs.ObjSize);

    int prot{};
    if (parse_prot(inputArgs.prot, prot) != 0) {
        return 1;
    }

    int flag{};
    if (parse_flag(inputArgs.flag, flag) != 0) {
        return 1;
    }

    void *buf = {};
    int rc{};
    if (inputArgs.BufType == "SPSC") {
        rc = Get_SpscRingBuf_e((SpscRingBuf_t **)&buf, ObjNum, ObjSize, inputArgs.shmPath.c_str(), prot, flag);
    } else if (inputArgs.BufType == "MPSC") {
        rc = Get_MpscRingBuf_e((MpscRingBuf_t **)&buf, ObjNum, ObjSize, inputArgs.shmPath.c_str(), prot, flag);
    } else if (inputArgs.BufType == "MPMC") {
        rc = Get_MpmcRingBuf_e((MpmcRingBuf_t **)&buf, ObjNum, ObjSize, inputArgs.shmPath.c_str(), prot, flag);
    } else if (inputArgs.BufType == "BLOCKED") {
        rc = Get_BlockRingBuf_e((BlockRingBuf_t **)&buf, ObjNum, ObjSize, inputArgs.shmPath.c_str(), prot, flag);
    } else {
        std::cerr << "Error: unknown BufType: " << inputArgs.BufType << " (expected SPSC, MPSC, MPMC, or BLOCKED)"
                  << std::endl;
        return 1;
    }

    if (rc != RINGBUF_SUCCESS) {
        std::cerr << "Error: " << RingBuf_strerror(rc) << std::endl;
        return rc;
    }

    std::cout << "Ring buffer created successfully" << std::endl;

    if (inputArgs.BufType == "SPSC") {
        Del_SpscRingBuf((SpscRingBuf_t *)buf);
    } else if (inputArgs.BufType == "MPSC") {
        Del_MpscRingBuf((MpscRingBuf_t *)buf);
    } else if (inputArgs.BufType == "MPMC") {
        Del_MpmcRingBuf((MpmcRingBuf_t *)buf);
    } else if (inputArgs.BufType == "BLOCKED") {
        Del_BlockRingBuf((BlockRingBuf_t *)buf);
    }
    return 0;
}
