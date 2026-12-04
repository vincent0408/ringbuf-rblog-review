// Simulate a producer that died after claiming a slot (CAS head_) but before publishing it.
#include <RBLog.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <fcntl.h>
int main(int c,char**v){ int fd=open(v[1],O_RDWR); atomic_size_t *head=mmap(0,64,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
  RBLog_t *lg; RBLogOpen(&lg,1024,v[1],v[2]);
  for(int i=0;i<5;i++) RBLog(lg,"before crash %d\n",i);
  sleep(1);
  atomic_fetch_add(head,1);           /* == a producer's successful CAS, then the process is killed */
  int ok=0,fail=0; for(int i=0;i<20000;i++){ if(RBLog(lg,"after crash %d\n",i)>=0) ok++; else fail++; usleep(20);} 
  printf("after simulated crash: accepted=%d rejected=%d\n",ok,fail); RBLogClose(lg); return 0; }
