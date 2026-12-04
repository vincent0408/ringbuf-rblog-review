#include <RBLog.h>
int main(int c,char**v){ RBLog_t *lg=NULL; int rc=RBLogOpen(&lg,1024,v[1],"X"); printf("RBLogOpen rc=%d\n",rc); return 0; }
