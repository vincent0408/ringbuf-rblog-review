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

MpscRingBuf_t *Get_MpscRingBuf(const size_t objNum, const size_t objSize, const char *shmPath, int prot, int flag)
{
    return (MpscRingBuf_t *) get_buf(objNum, objSize, shmPath, prot, flag, MPSC_SLOT);
}

void Del_MpscRingBuf(MpscRingBuf_t *p)
{
    del_buf((RingBuf_t *) p);
}

#if DEBUG
ssize_t Push_MpscRingBuf(MpscRingBuf_t *p, void *args, testFunc cb, Time_diff_t *arr, char buf[], Obj *o, size_t size)
#else
ssize_t Push_MpscRingBuf(MpscRingBuf_t *p, void *args, size_t size)
#endif
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, PRODUCER); 
    RingBuf_t *r = GET_PURE_RING(entry->r);
    if (size > r->objSize_) {
        return RINGBUF_PUSH_SIZE_TOO_LARGE;
    }

    // 先取head或先取tail，在對於判斷是否滿，其意義上的差別
    // - 先取head: tail還在往前跑，取出tail時，diff可能 < 0(false full)，diff的值的範圍為-SIZE_MAX <= diff <= r->objNum_，
    //   但實際的可能更大，此為低估
    // - 先取tail: head還在往前跑，取出head時，diff可能 >= r->objNum_(false full)，但實際的一定比較小，此為高估
    if (NEED_RELOAD_N(entry->r, HEAD_BIT)) {
        entry->local_head = atomic_load_explicit(&r->head_, memory_order_acquire);
    }
    ssize_t diff = (ssize_t) (entry->local_head - entry->local_tail);
    if (__glibc_unlikely(diff >= (ssize_t) r->objNum_)) {
        entry->local_head = atomic_load_explicit(&r->head_, memory_order_acquire);
        entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
        diff = (ssize_t) (entry->local_head - entry->local_tail);
        if (__glibc_unlikely(diff >= (ssize_t) r->objNum_)) {
            SET_BIT_N(entry->r, HEAD_BIT);
            return RINGBUF_FULL;
        }
    }

    if (__glibc_unlikely(diff < 0)) {
        SET_BIT_N(entry->r, HEAD_BIT);
        return RINGBUF_FALSE_FULL;
    }

    size_t expected_head = entry->local_head;
    if (!atomic_compare_exchange_strong_explicit(&r->head_, &expected_head, expected_head + 1, memory_order_acq_rel, memory_order_relaxed)) {
        entry->local_head = expected_head;
        CLR_BIT_N(entry->r, HEAD_BIT);
        return RINGBUF_CONTENTION;
    }
    entry->local_head = expected_head + 1;
#if DEBUG
    cb(arr, o->seq, buf, o);
#endif
    const size_t idx = expected_head & r->mask_;
    RINGBUF_PREFETCH_W(&GET_BUFFER(r)[((expected_head + 1) & r->mask_) * r->objSize_]);
    memcpy(&GET_BUFFER(r)[idx * r->objSize_], args, size);
    atomic_store_explicit(&GET_SLOT(r, idx), SLOT_VALID, memory_order_release);

    // 根據contention程度，SET_BIT_N的做法比較保守
    // 因為producer下次進來，head可能已經被其他producer更新了，所以下次主動更新local_head以減少CAS失敗的機率
    SET_BIT_N(entry->r, HEAD_BIT);
    return expected_head;
}

ssize_t Pop_MpscRingBuf(MpscRingBuf_t *p, void *buf, size_t size)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER);  
    RingBuf_t *r = GET_PURE_RING(entry->r);
    if (size > r->objSize_) {
        return RINGBUF_POP_SIZE_TOO_LARGE;
    }

    const size_t expected_tail = entry->local_tail;
    const size_t idx = expected_tail & r->mask_;
    const enum SlotStat slot_stat = atomic_load_explicit(&GET_SLOT(r, idx), memory_order_acquire);
    if (__glibc_likely(slot_stat & SLOT_VALID)) {
        entry->local_tail = expected_tail + 1;
        RINGBUF_PREFETCH_R(&GET_SLOT(r, (expected_tail + 1) & r->mask_));
        RINGBUF_PREFETCH_R(&GET_BUFFER(r)[((expected_tail + 1) & r->mask_) * r->objSize_]);
        memcpy(buf, &GET_BUFFER(r)[idx * r->objSize_], size);
        atomic_store_explicit(&GET_SLOT(r, idx), SLOT_EMPTY, memory_order_relaxed);
        atomic_store_explicit(&r->tail_, expected_tail + 1, memory_order_release);
        return expected_tail;
    } else if (slot_stat & SLOT_EMPTY) {
        return RINGBUF_EMPTY;
    }
    atomic_store_explicit(&GET_SLOT(r, idx), SLOT_EMPTY, memory_order_relaxed);
    atomic_store_explicit(&r->tail_, expected_tail + 1, memory_order_release);
    printf("Invalid slot state, slot_stat: %d, head[%lu],tail[%lu]\n", slot_stat, atomic_load_explicit(&r->head_, memory_order_acquire), atomic_load_explicit(&r->tail_, memory_order_acquire));
    return RINGBUF_SLOT_STAT_UNKNOWN;
}

int Pop_w_cb_MpscRingBuf(MpscRingBuf_t *p, Pop_cb cb, void *args)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER);
    RingBuf_t *r = GET_PURE_RING(entry->r);

    const size_t expected_tail = entry->local_tail;
    const size_t idx = expected_tail & r->mask_;
    const enum SlotStat slot_stat = atomic_load_explicit(&GET_SLOT(r, idx), memory_order_acquire);
    if (__glibc_likely(slot_stat & SLOT_VALID)) {
        entry->local_tail = expected_tail + 1;
        RINGBUF_PREFETCH_R(&GET_SLOT(r, (expected_tail + 1) & r->mask_));
        RINGBUF_PREFETCH_R(&GET_BUFFER(r)[((expected_tail + 1) & r->mask_) * r->objSize_]);
        int rc = cb(&GET_BUFFER(r)[idx * r->objSize_], args);
        atomic_store_explicit(&GET_SLOT(r, idx), SLOT_EMPTY, memory_order_relaxed);
        atomic_store_explicit(&r->tail_, expected_tail + 1, memory_order_release);
        return rc;
    } else if (slot_stat & SLOT_EMPTY) {
        return RINGBUF_EMPTY;
    }
    atomic_store_explicit(&GET_SLOT(r, idx), SLOT_EMPTY, memory_order_relaxed);
    atomic_store_explicit(&r->tail_, expected_tail + 1, memory_order_release);
    printf("Invalid slot state, slot_stat: %d, head[%lu],tail[%lu]\n", slot_stat, atomic_load_explicit(&r->head_, memory_order_acquire), atomic_load_explicit(&r->tail_, memory_order_acquire));
    return RINGBUF_SLOT_STAT_UNKNOWN;
}

bool Is_empty_MpscRingBuf(MpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);

    return curr_head == curr_tail;
}

bool Is_full_MpscRingBuf(MpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);
    return (curr_head - curr_tail) >= r->objNum_;
}

size_t Capacity_MpscRingBuf(MpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    return r->objNum_;
}

size_t Size_MpscRingBuf(MpscRingBuf_t *p)
{
    RingBuf_t *r = (RingBuf_t *) p;
    size_t curr_head = atomic_load_explicit(&r->head_, memory_order_relaxed);
    size_t curr_tail = atomic_load_explicit(&r->tail_, memory_order_relaxed);
    return curr_head - curr_tail;
}
