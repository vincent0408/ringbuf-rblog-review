// messages around/over logMaxLen (1024)
#include <RBLog.h>
int main(int c,char**v){ RBLog_t *lg; if(RBLogOpen(&lg,1024,v[1],v[2])<0){puts("open fail");return 1;}
  int lens[]={10,1022,1023,1024,1025,2000,3000}; static char s[4000];
  for(unsigned k=0;k<sizeof lens/sizeof *lens;k++){ memset(s,'A'+k,lens[k]); s[lens[k]]=0; int rc=RBLog(lg,"%s\n",s);
    printf("payload %4d chars (+\\n): rc=%d %s\n",lens[k],rc, rc<0?RingBuf_strerror(rc):""); }
  RBLogClose(lg); return 0; }
