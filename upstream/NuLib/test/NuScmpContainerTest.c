
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

#include "NuThread.h"
#include "NuScmpContainer.h"
#include "NuTuneTools.h"

#define THREAD_NUM 10

typedef struct _Argu_t_ {
	int Quit;
	base_lockless_queue_t *Que;
} Argu_t;

typedef struct _data_t_ {
	base_lockless_node_t node;
	size_t threadNo;
	char Value[64];
} data_t;

void *_thdPush(void *obj) {
	Argu_t *argu = (Argu_t *)obj;
	data_t *data = NULL;
	
	for (int i = 0; i < 10; i++) {
		data = (data_t *)malloc(sizeof(data_t));
		if (data != NULL) {
			data->threadNo = NuThdSelf();
			sprintf(data->Value, "%010d", i);
			base_lockless_queue_push(argu->Que, data);
		}
	}

	return NULL;
}

void *_thdPop(void *obj) {
	int iRC = 0;
	Argu_t *argu = (Argu_t *)obj;
	data_t *data = NULL;
	while(argu->Quit == 0) {
		iRC = base_lockless_queue_pop(argu->Que, (void **)&data);
		if (iRC == 0) {
			printf("recv [%ld][%s]\n", data->threadNo, data->Value);
			free(data);
		} else {
			//printf("recv []\n");
		}
	}
	return NULL;
}

void test(base_lockless_queue_t *que) 
{
	int iRC = 0;
	data_t *data = NULL;

	// push 	
	for (int i = 0; i < 10; i++) {
		data = (data_t *)malloc(sizeof(data_t));
		if (data != NULL) {
			sprintf(data->Value, "%010d", i);
			base_lockless_queue_push(que, data);
		}
	}

	// pop 
	for (int i = 0; i < 5; i++) {
		iRC = base_lockless_queue_pop(que, (void **)&data);
		if (iRC == 0) {
			printf("recv [%s]\n", data->Value);
			free(data);
		}
	}
	
	// clear 
	base_lockless_queue_clear(que, &free);
}

int main()
{
	int i = 0;
	NuThread_t aryPush[THREAD_NUM];
	NuThread_t thdPop;
	Argu_t argu = { 
		            .Quit = 0,
					.Que = NULL
		          };

	argu.Que = base_lockless_queue_new();

	// test function 
	// ------------------------------------------
	test(argu.Que);

	// test treading 
	// ------------------------------------------
	// create pop thread 
	NuThdCreate(&_thdPop, &argu, &thdPop);

	for(i = 0; i < THREAD_NUM; i++)
	{
		NuThdCreate(&_thdPush, &argu, &aryPush[i]);
	}

	for(i = 0; i < THREAD_NUM; i++)
	{
		NuThdJoin(aryPush[i]);

		printf("join\n");
	}

	sleep(1);

	argu.Quit = 1;

	NuThdJoin(thdPop);
	// ------------------------------------------

	base_lockless_queue_destroy(argu.Que);

	return 0;
}
