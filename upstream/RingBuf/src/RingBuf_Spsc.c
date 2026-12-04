#include <assert.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "RingBuf_cache.h"
#include "RingBuf_debug.h"
#include "RingBuf_private.h"
#include "RingBuf_public.h"

SpscRingBuf_t *Get_SpscRingBuf(const size_t objNum, const size_t objSize, const char *shmPath, int prot, int flag)
{
    return (SpscRingBuf_t* ) get_buf(objNum, objSize, shmPath, prot, flag, NO_SLOT);
}

void Del_SpscRingBuf(SpscRingBuf_t *p)
{
    del_buf((RingBuf_t *) p);
}

void *Begin_push_SpscRingBuf(SpscRingBuf_t *p)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, PRODUCER); 
    RingBuf_t *r = (RingBuf_t *) entry->r;
    const size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    
    if (curr_head - entry->local_tail >= r->objNum_) {
        entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
        if ((curr_head - entry->local_tail) >= r->objNum_) {
            return NULL;
        }
    }

    const size_t idx = curr_head & r->mask_;
    return &GET_BUFFER(r)[idx * r->objSize_];
}

void End_push_SpscRingBuf(SpscRingBuf_t *p)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, PRODUCER); 
    RingBuf_t *r = (RingBuf_t *) entry->r;
    atomic_store_explicit(&r->head_, ++entry->local_head, memory_order_release);
}

void *Begin_pop_SpscRingBuf(SpscRingBuf_t *p)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER); 
    RingBuf_t *r = (RingBuf_t *) entry->r;
    const size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);
    if (entry->local_head == curr_tail) {
        entry->local_head = atomic_load_explicit(&r->head_, memory_order_acquire);
        if (entry->local_head == curr_tail) {
            return NULL;
        }
    }

    const size_t idx = curr_tail & r->mask_;
    return &GET_BUFFER(r)[idx * r->objSize_];
}

void End_pop_SpscRingBuf(SpscRingBuf_t *p)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER); 
    RingBuf_t *r = (RingBuf_t *) entry->r;
    atomic_store_explicit(&r->tail_, ++entry->local_tail, memory_order_release);
}

#if DEBUG
ssize_t Push_SpscRingBuf(SpscRingBuf_t *p, void *args, testFunc cb, Time_diff_t *arr, char buf[], Obj *o, size_t size)
#else
ssize_t Push_SpscRingBuf(SpscRingBuf_t *p, void *args, size_t size)
#endif
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, PRODUCER); 
    RingBuf_t *r = (RingBuf_t *) entry->r;
    if (size > r->objSize_) {
        return RINGBUF_PUSH_SIZE_TOO_LARGE;
    }

    if (entry->local_head - entry->local_tail >= r->objNum_) {
        entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
        if ((entry->local_head - entry->local_tail) >= r->objNum_) {
            return RINGBUF_FULL;
        }
    }
    const size_t expected_head = entry->local_head;
    entry->local_head = expected_head + 1;
#if DEBUG
    cb(arr, o->seq, buf, o);
#endif
    const size_t idx = expected_head & r->mask_;
    RINGBUF_PREFETCH_W(&GET_BUFFER(r)[((expected_head + 1) & r->mask_) * r->objSize_]);
    memcpy(&GET_BUFFER(r)[idx * r->objSize_], args, size);
    atomic_store_explicit(&r->head_, expected_head + 1, memory_order_release);
    return expected_head;
}

ssize_t Pop_SpscRingBuf(SpscRingBuf_t *p, void *buf, size_t size)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER); 
    RingBuf_t *r = (RingBuf_t *) entry->r;
    if (size > r->objSize_) {
        return RINGBUF_POP_SIZE_TOO_LARGE;
    }

    if (entry->local_head == entry->local_tail) {
        entry->local_head = atomic_load_explicit(&r->head_, memory_order_acquire);
        if (entry->local_head == entry->local_tail) {
            return RINGBUF_EMPTY;
        }
    }
    const size_t expected_tail = entry->local_tail;
    entry->local_tail = expected_tail + 1;

    const size_t idx = expected_tail & r->mask_;
    RINGBUF_PREFETCH_R(&GET_BUFFER(r)[((expected_tail + 1) & r->mask_) * r->objSize_]);
    memcpy(buf, &GET_BUFFER(r)[idx * r->objSize_], size);
    atomic_store_explicit(&r->tail_, expected_tail + 1, memory_order_release);
    return expected_tail;
}

bool Is_empty_SpscRingBuf(SpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);
    return curr_head == curr_tail;
}

bool Is_full_SpscRingBuf(SpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    const size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    const size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);
    return ((curr_head - curr_tail) >= r->objNum_);
}

size_t Capacity_SpscRingBuf(SpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    return r->objNum_;
}

size_t Size_SpscRingBuf(SpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    const size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    const size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);
    return curr_head - curr_tail;
}
