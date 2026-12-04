#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>
#include "RingBuf_public.h"
typedef struct { unsigned pid; unsigned long seq; unsigned long chk; char pad[40]; } M;
static int TYPE, NP, NC; static unsigned long N; static void *R;
static atomic_ulong consumed; static unsigned char *seen; static atomic_ulong dups, bad, order;
static ssize_t push(M*m){ switch(TYPE){case 0:return Push_SpscRingBuf(R,m,sizeof *m);case 1:return Push_MpscRingBuf(R,m,sizeof *m);case 2:return Push_MpmcRingBuf(R,m,sizeof *m);default:return Push_BlockRingBuf(R,m,sizeof *m);} }
static ssize_t pop(M*m){ switch(TYPE){case 0:return Pop_SpscRingBuf(R,m,sizeof *m);case 1:return Pop_MpscRingBuf(R,m,sizeof *m);case 2:return Pop_MpmcRingBuf(R,m,sizeof *m);default:return Pop_BlockRingBuf(R,m,sizeof *m);} }
static void* prod(void*a){ unsigned id=(unsigned)(long)a; M m={0}; m.pid=id;
  for(unsigned long i=0;i<N;i++){ m.seq=i; m.chk=(i*0x9E3779B97F4A7C15ULL)^id; while(push(&m)<0) cpu_relax(); } return 0;}
static void* cons(void*a){ M m; unsigned long *last=calloc(NP,sizeof *last); for(int i=0;i<NP;i++) last[i]=~0UL;
  while(atomic_load(&consumed) < N*NP){ if(pop(&m)<0){cpu_relax(); continue;}
    if(m.pid>=(unsigned)NP||m.seq>=N||m.chk!=((m.seq*0x9E3779B97F4A7C15ULL)^m.pid)){atomic_fetch_add(&bad,1);} else {
      if(__atomic_exchange_n(&seen[m.pid*N+m.seq],1,__ATOMIC_RELAXED)) atomic_fetch_add(&dups,1);
      if(last[m.pid]!=~0UL && m.seq<=last[m.pid]) atomic_fetch_add(&order,1); last[m.pid]=m.seq; }
    atomic_fetch_add(&consumed,1);} free(last); return 0;}
int main(int c,char**v){ TYPE=atoi(v[1]); NP=atoi(v[2]); NC=atoi(v[3]); N=strtoul(v[4],0,10); size_t cap=strtoul(v[5],0,10);
  switch(TYPE){case 0:R=Get_SpscRingBuf(cap,sizeof(M),NULL,MAP_MALLOC,0);break;case 1:R=Get_MpscRingBuf(cap,sizeof(M),NULL,MAP_MALLOC,0);break;
   case 2:R=Get_MpmcRingBuf(cap,sizeof(M),NULL,MAP_MALLOC,0);break;default:R=Get_BlockRingBuf(cap,sizeof(M),NULL,MAP_MALLOC,0);}
  seen=calloc(NP*N,1); pthread_t t[64];
  for(int i=0;i<NC;i++) pthread_create(&t[i],0,cons,0);
  for(int i=0;i<NP;i++) pthread_create(&t[NC+i],0,prod,(void*)(long)i);
  for(int i=0;i<NP+NC;i++) pthread_join(t[i],0);
  unsigned long missing=0; for(unsigned long i=0;i<NP*N;i++) if(!seen[i]) missing++;
  const char*nm[]={"SPSC","MPSC","MPMC","BLOCK"};
  printf("%-5s %dp%dc N=%lu cap=%zu : missing=%lu dups=%lu corrupt=%lu per-producer-order-violations=%lu\n",nm[TYPE],NP,NC,N,cap,missing,(unsigned long)dups,(unsigned long)bad,(unsigned long)order);
  return 0;}
