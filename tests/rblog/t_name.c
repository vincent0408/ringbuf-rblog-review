#include <RBLog.h>
int main(int c,char**v){ for(int i=2;i<c;i++){ RBLog_t *lg; if(RBLogOpen(&lg,1024,v[1],v[i])<0){puts("open fail");return 1;} RBLog(lg,"from name [%s]\n",v[i]); RBLogClose(lg);} return 0; }
