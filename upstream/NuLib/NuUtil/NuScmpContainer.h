
#include <stdint.h>
#include <stdatomic.h>
#include "NuCommon.h"

#ifndef _NUSCMPCONTAINER_H
#define _NUSCMPCONTAINER_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _STDATOMIC_H

/* FIFO list (lockless queue) 
 * multiple write, single read 
 * single consumer multiple producer
 * ref. https://github.com/jserv/hungry-birds 
 * */
/* ----------------------------------------------------------- */
typedef struct _base_lockless_node_t {
	atomic_uintptr_t next;
} base_lockless_node_t;

typedef struct _base_lockless_queue_t {
	atomic_uintptr_t head;
	atomic_uintptr_t tail;
} base_lockless_queue_t;

// private functions 
// ------------------------------------------------
NU_ATTR_INLINE 
static inline int base_lockless_queue_hasFront(base_lockless_queue_t *que) {
    return (atomic_load(&(que->head)) == 0) ? -1 : 0;
}

// public functions
// ------------------------------------------------
/* create */
base_lockless_queue_t *base_lockless_queue_new();

/* destroy */
void base_lockless_queue_destroy(base_lockless_queue_t *que);

/* clear */
void base_lockless_queue_clear(base_lockless_queue_t *que, void (*cb)(void *));

/* push */
NU_ATTR_INLINE 
static inline int base_lockless_queue_push(base_lockless_queue_t *que, void *data) 
{
	if (data == NULL) { 
		return -1;
	}

	base_lockless_node_t *node = (base_lockless_node_t *)(data);
	atomic_init(&(node->next), 0);

	base_lockless_node_t *oldone = (base_lockless_node_t *)atomic_exchange(&(que->tail), (uintptr_t)node);

    if (oldone) {
        atomic_store(&(oldone->next), (uintptr_t)node);
    } else {
        atomic_store(&(que->head), (uintptr_t)node);
    }

	return 0;
}

/* pop */
NU_ATTR_INLINE 
static inline int base_lockless_queue_pop(base_lockless_queue_t *que, void **data)
{
	if (base_lockless_queue_hasFront(que) < 0) {
		return -1;
	}

    /* get the head */
    base_lockless_node_t *popped = (base_lockless_node_t *) atomic_load(&(que->head));
    base_lockless_node_t *compare = popped;

    /* set the tail and head to nothing if they are the same */
    if (atomic_compare_exchange_strong(&(que->tail), &compare, 0)) {
        compare = popped;
        /* it is possible for another thread to have pushed after
         * we swap out the tail. In this case, the head will be different
         * then what was popped, so we just do a blind exchange regardless
         * of the result.
         */
        atomic_compare_exchange_strong(&(que->head), &compare, 0);
    } else {
        /* tail is different from head, set the head to the next value */
        base_lockless_node_t *newone = 0;
        while (!newone) {
            /* it is possible that the next node has not been assigned yet,
             * so just spin until the pushing thread stores the value.
	         */
            newone = (base_lockless_node_t *) atomic_load(&(popped->next));
        }
        atomic_store(&(que->head), (uintptr_t) newone);
    }

    (*data) = (void *)popped;
    return 0;
}

#endif // _STDATOMIC_H

#ifdef __cplusplus
}
#endif

#endif /* _NUSCMPCONTAINER_H */

