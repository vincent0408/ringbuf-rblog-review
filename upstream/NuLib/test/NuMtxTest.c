#include <stdio.h>
#include <stdlib.h>
#include <sched.h>

#include "NuThread.h"
#include "NuMutex.h"

void *testThd(void *argu) {
	NuMutex_t *mtx = (NuMutex_t *)argu;

	printf("test Thd \n");
	NuMutexLock(mtx);
	printf("test Thd lock\n");
	sleep(5);
	printf("test Thd unlock\n");
	NuMutexUnLock(mtx);
	printf("test Thd done\n");
	return NULL;
}

int main() {
	int rc = 0;
	NuThread_t thd = 0;
	NuMutex_t mtx;

	NuMutexInit(&mtx);
	printf("start\n");

	rc = NuThdCreate(&testThd, (void *)&mtx , &thd);
	printf("rc = %d, thd=%ld\n", rc, thd);
	sleep(1);

	for(;;) {
		rc = NuMutexTryLock(&mtx);
		printf("rc = %d\n", rc);
		if (rc != 0) {
			sleep(1);
			continue;
		} else {
			printf("rc = %d break\n", rc);
			NuMutexUnLock(&mtx);
			break;
		}
	}

	NuThdJoin(thd);

	printf("stop\n");

	return 0;
}
