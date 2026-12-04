#include <RBLog.h>
#include <time.h>
int main(int c,char**v){ RBLog_t *lg; RBLogOpen(&lg,1024,v[1],"L"); struct timespec a,b; int n=100000; clock_gettime(CLOCK_MONOTONIC,&a);
 for(int i=0;i<n;i++) RBLog(lg,"latency test %d value=%f\n",i,i*1.5); clock_gettime(CLOCK_MONOTONIC,&b);
 printf("producer avg cost per RBLog call: %.0f ns\n",((b.tv_sec-a.tv_sec)*1e9+(b.tv_nsec-a.tv_nsec))/n); return 0; }
