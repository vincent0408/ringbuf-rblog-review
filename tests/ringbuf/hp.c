#define _GNU_SOURCE
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <sys/mman.h>
#include "RingBuf_public.h"
int main(void){SpscRingBuf_t*r;int rc=Get_SpscRingBuf_e(&r,1024,1088,NULL,MAP_SHM|MAP_NEW,MAP_SHARED|MAP_HUGETLB);printf("anon+HUGETLB rc=%d %s\n",rc,RingBuf_strerror(rc));rc=Get_SpscRingBuf_e(&r,1024,1088,"/dev/shm/hp",MAP_SHM|MAP_NEW,MAP_SHARED|MAP_HUGETLB);printf("/dev/shm+HUGETLB rc=%d %s\n",rc,RingBuf_strerror(rc));return 0;}
