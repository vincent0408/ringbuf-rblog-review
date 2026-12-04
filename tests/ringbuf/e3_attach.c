#include <stdio.h>
#include <unistd.h>
#include "RingBuf_public.h"
int main(int c,char**v){ unlink(v[1]); SpscRingBuf_t *r=Attach_SpscRingBuf(v[1]); printf("Attach returned %p\n",(void*)r); return 0; }
