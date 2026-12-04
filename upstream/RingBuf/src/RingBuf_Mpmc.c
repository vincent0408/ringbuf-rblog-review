#include <assert.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "RingBuf_cache.h"
#include "RingBuf_debug.h"
#include "RingBuf_private.h"
#include "RingBuf_public.h"

MpmcRingBuf_t *Get_MpmcRingBuf(const size_t objNum, const size_t objSize, const char *shmPath, int prot, int flag)
{
    return (MpmcRingBuf_t *) get_buf(objNum, objSize, shmPath, prot, flag, MPMC_SLOT);
}

void Del_MpmcRingBuf(MpmcRingBuf_t *p)
{
    del_buf((RingBuf_t *) p);
}

#if DEBUG
ssize_t Push_MpmcRingBuf(MpmcRingBuf_t *p, void *args, testFunc cb, Time_diff_t *arr, char buf[], Obj *o, size_t size)
#else
ssize_t Push_MpmcRingBuf(MpmcRingBuf_t *p, void *args, size_t size)
#endif
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, PRODUCER); 
    RingBuf_t *r = GET_PURE_RING(entry->r);
    if (size > r->objSize_) {
        return RINGBUF_PUSH_SIZE_TOO_LARGE;
    }

    if (NEED_RELOAD_N(entry->r, HEAD_BIT)) {
        entry->local_head = atomic_load_explicit(&r->head_, memory_order_acquire);
    }
    size_t expected_head = entry->local_head;  // 取得目前 head
    size_t idx = expected_head & r->mask_;
    size_t seq = atomic_load_explicit(&GET_SLOT(r, idx), memory_order_acquire);  // 讀取 slot seq

    /* consumer 讀完之後會把 slot 內的 seq 設為 consumer 當下拿到的 tail + objNum
     * producer 繞了一圈會回到這格，如果 buf 這格是空的，slot seq 會等於 head */
    intptr_t dif = (intptr_t) seq - (intptr_t) expected_head;

    if (dif > 0) {
        /* 假如 thd a 取了 idx ，但還沒算出 seq 就突然停住，thd b 進來了並成功跑完下面流程
         * 此時 thd a 又開始動，取到 b 更新的 seq，此時的 seq 會比 expected_head 還大 */
        SET_BIT_N(entry->r, HEAD_BIT);
        return RINGBUF_CONTENTION;
    } else if (dif < 0) {
        /* 如果消費者速度太慢，生產者繞一圈追上來
         * 因為 seq 還沒被 consumer 更新成他的 tail + objNum，所以 head 會比較大 */
        SET_BIT_N(entry->r, HEAD_BIT);
        return RINGBUF_FULL;
    }

    // 只有成功把 head + 1 的人才有寫入權
    if (!atomic_compare_exchange_strong_explicit(&r->head_, &expected_head, expected_head + 1, memory_order_acq_rel, memory_order_relaxed)) {
        // CAS 失敗，head 已被其他 producer 更新，重試
        entry->local_head = expected_head;
        CLR_BIT_N(entry->r, HEAD_BIT);
        return RINGBUF_CONTENTION;
    }
    entry->local_head = expected_head + 1;
    RINGBUF_PREFETCH_W(&GET_BUFFER(r)[((expected_head + 1) & r->mask_) * r->objSize_]);
    RINGBUF_PREFETCH_R(&GET_SLOT(r, (expected_head + 1) & r->mask_));
#if DEBUG
    cb(arr, o->seq, buf, (Obj *) args);
#endif
    memcpy(&GET_BUFFER(r)[idx * r->objSize_], args, size);

    // 將 slot 的 seq 設為 當下的 head + 1，表示這格已經好了
    atomic_store_explicit(&GET_SLOT(r, idx), expected_head + 1, memory_order_release);
    SET_BIT_N(entry->r, HEAD_BIT);
    return expected_head;
}

ssize_t Pop_MpmcRingBuf(MpmcRingBuf_t *p, void *buf, size_t size)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER); 
    RingBuf_t *r = GET_PURE_RING(entry->r);
    if (size > r->objSize_) {
        return RINGBUF_POP_SIZE_TOO_LARGE;
    }
    
    if (NEED_RELOAD_N(entry->r, TAIL_BIT)) {
        entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
    }
    size_t expected_tail = entry->local_tail;  /* 取得目前 tail */
    size_t idx = expected_tail & r->mask_;
    size_t seq = atomic_load_explicit(&GET_SLOT(r, idx), memory_order_acquire);  /* 讀取 slot seq */

    /* 如果 seq 比 tail 大 1， 代表這格有資料可讀 */
    intptr_t dif = (intptr_t) seq - (intptr_t) (expected_tail + 1);

    if (dif > 0) {
        /* 假如 thd a 取了 idx ，但還沒算出 seq 就突然停住，thd b 進來了並成功跑完下面流程
         * 此時 thd a 又開始動，取到 b 更新的 seq，此時的 seq 會比 expected_tail + 1 還大 */
        // entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
        SET_BIT_N(entry->r, TAIL_BIT);
        return RINGBUF_CONTENTION;
    } else if (dif < 0) {
        /* 如果生產者速度太慢，消費者追上來
         * 因為 seq 還沒被生產者更新成他的 head + 1，所以 expected_tail + 1 會比較大 */
        SET_BIT_N(entry->r, TAIL_BIT);
        return RINGBUF_EMPTY;
    }

    /* 只有成功把 tail + 1 的人才有寫入權 */
    if (!atomic_compare_exchange_strong_explicit(&r->tail_, &expected_tail, expected_tail + 1, memory_order_acq_rel, memory_order_relaxed)) {
        /* CAS 失敗，tail 已被其他 consumer 更新 */
        entry->local_tail = expected_tail;
        CLR_BIT_N(entry->r, TAIL_BIT);
        return RINGBUF_CONTENTION;
    }
    entry->local_tail = expected_tail + 1;
    RINGBUF_PREFETCH_R(&GET_SLOT(r, (expected_tail + 1) & r->mask_));
    RINGBUF_PREFETCH_R(&GET_BUFFER(r)[((expected_tail + 1) & r->mask_) * r->objSize_]);
    memcpy(buf, &GET_BUFFER(r)[idx * r->objSize_], size);

    /* 將 slot 的 seq 設為 當下的 tail + objNum，表示這格是空的 */
    atomic_store_explicit(&GET_SLOT(r, idx), expected_tail + r->objNum_, memory_order_release);
    SET_BIT_N(entry->r, TAIL_BIT);
    return expected_tail;
}

int Pop_w_cb_MpmcRingBuf(MpmcRingBuf_t *p, Pop_cb cb, void *args)
{
    CacheEntry_t *entry = get_cache_entry((RingBuf_t *)p, CONSUMER); 
    RingBuf_t *r = GET_PURE_RING(entry->r);

    if (NEED_RELOAD_N(entry->r, TAIL_BIT)) {
        entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
    }
    size_t expected_tail = entry->local_tail;  /* 取得目前 tail */
    size_t idx = expected_tail & r->mask_;
    size_t seq = atomic_load_explicit(&GET_SLOT(r, idx), memory_order_acquire);  /* 讀取 slot seq */

    /* 如果 seq 比 tail 大 1， 代表這格有資料可讀 */
    intptr_t dif = (intptr_t) seq - (intptr_t) (expected_tail + 1);

    if (dif > 0) {
        /* 假如 thd a 取了 idx ，但還沒算出 seq 就突然停住，thd b 進來了並成功跑完下面流程
         * 此時 thd a 又開始動，取到 b 更新的 seq，此時的 seq 會比 expected_tail + 1 還大 */
        // entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
        SET_BIT_N(entry->r, TAIL_BIT);
        return RINGBUF_CONTENTION;
    } else if (dif < 0) {
        /* 如果生產者速度太慢，消費者追上來
         * 因為 seq 還沒被生產者更新成他的 head + 1，所以 expected_tail + 1 會比較大 */
        SET_BIT_N(entry->r, TAIL_BIT);
        return RINGBUF_EMPTY;
    }

    /* 只有成功把 tail + 1 的人才有寫入權 */
    if (!atomic_compare_exchange_strong_explicit(&r->tail_, &expected_tail, expected_tail + 1, memory_order_acq_rel, memory_order_relaxed)) {
        /* CAS 失敗，tail 已被其他 consumer 更新 */
        entry->local_tail = expected_tail;
        CLR_BIT_N(entry->r, TAIL_BIT);
        return RINGBUF_CONTENTION;
    }
    entry->local_tail = expected_tail + 1;
    RINGBUF_PREFETCH_R(&GET_SLOT(r, (expected_tail + 1) & r->mask_));
    RINGBUF_PREFETCH_R(&GET_BUFFER(r)[((expected_tail + 1) & r->mask_) * r->objSize_]);
    int rc = cb(&GET_BUFFER(r)[idx * r->objSize_], args);

    /* 將 slot 的 seq 設為 當下的 tail + objNum，表示這格是空的 */
    atomic_store_explicit(&GET_SLOT(r, idx), expected_tail + r->objNum_, memory_order_release);
    SET_BIT_N(entry->r, TAIL_BIT);
    return rc;
}
