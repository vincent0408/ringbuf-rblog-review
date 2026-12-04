
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

#include "NuThread.h"
#include "NuTuneTools.h"
#include "NuQuickLog.h"

#define THREAD_NUM 10

typedef struct _Argu_t_ {
	int Quit;
	NuQuickLog_t *LogObj;
} Argu_t;

void *_thdWriteLog(void *obj) {
	Argu_t *argu = (Argu_t *)obj;
	
	for(int i = 0; i < 100; i++) {
	//	NuQuickLog(argu->LogObj, "%ld-0123456789\n",  NuThdSelf());
		NuQuickLog(argu->LogObj, "TEST1 testfunction\n");
	}
	return NULL;
}

int main()
{
	int i = 0;
	NuThread_t aryThds[THREAD_NUM];
	Argu_t argu = { 
		            .Quit = 0,
					.LogObj = NULL
		          };

	NuQuickLogOpen(&(argu.LogObj), "./", "test");
	// test treading 
	// ------------------------------------------

	for(i = 0; i < THREAD_NUM; i++)
	{
		NuThdCreate(&_thdWriteLog, &argu, &aryThds[i]);
	}

	for(i = 0; i < THREAD_NUM; i++)
	{
		NuThdJoin(aryThds[i]);

		printf("join\n");
	}

	sleep(1);

	argu.Quit = 1;

	if (argu.LogObj != NULL) {
		NuQuickLogClose(argu.LogObj);
	}
	// ------------------------------------------


	return 0;
}
