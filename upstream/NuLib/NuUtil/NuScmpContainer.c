#include "NuScmpContainer.h"

#ifdef _STDATOMIC_H
// ------------------------------------------------
base_lockless_queue_t *base_lockless_queue_new() 
{
	base_lockless_queue_t *que = (base_lockless_queue_t *)malloc(sizeof(base_lockless_queue_t));
	if (que != NULL) {
		memset(que, 0x00, sizeof(base_lockless_queue_t));
		atomic_init(&(que->head), 0);
		atomic_init(&(que->tail), 0);
	}
	return que;
}

void base_lockless_queue_destroy(base_lockless_queue_t *que) 
{
	if (que != NULL) {
		free(que);
	}
	return;
}

void base_lockless_queue_clear(base_lockless_queue_t *que, void (*cb)(void *)) 
{
	void *data;
	while(base_lockless_queue_pop(que, &data) == 0) {
		cb(data);
	}
}

#endif
