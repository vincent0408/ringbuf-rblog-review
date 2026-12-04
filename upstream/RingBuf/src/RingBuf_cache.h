#pragma once

#include "RingBuf_private.h"

#define CACHE_SET 64
#define SET_MASK (CACHE_SET - 1)
#define WAYS 2
#define GOLDEN_RATIIO_64 0x9E3779B97F4A7C15ULL
#define SHIFT_AMOUNT (64 - __builtin_ctz(CACHE_SET))

typedef struct _CacheEntry
{
    RingBuf_t *r;
    uint64_t local_head;
    uint64_t local_tail;
} CacheEntry_t;

typedef struct _CacheBucket
{
    CacheEntry_t entries[WAYS];
    uint32_t replace_idx;
} __attribute__((__aligned__(CACHE_LINE_SIZE))) CacheBucket_t;

static __thread CacheBucket_t cache_2way[CACHE_SET] __attribute__((__aligned__(CACHE_LINE_SIZE)));

enum CharacterType_t {
    PRODUCER = 1 << 0,
    CONSUMER = 1 << 1, 
};

#define HEAD_BIT 0
#define TAIL_BIT 1

#define SET_BIT_N(r_, n_)             \
    do {                              \
        uintptr_t _r = (uintptr_t)r_; \
        _r |= 1ULL << n_;             \
        r_ = (void *) _r;             \
    } while (0)

#define CLR_BIT_N(r_, n_)             \
    do {                              \
        uintptr_t _r = (uintptr_t)r_; \
        _r &= ~(1ULL << n_);          \
        r_ = (void *) _r;             \
    } while (0)

#define NEED_RELOAD_N(r_, n_) (((uintptr_t)r_) & (1ULL << n_))
#define GET_PURE_RING(r_) ((void *)(((uintptr_t)r_) & ~((1ULL << HEAD_BIT) | (1ULL << TAIL_BIT))))

    __attribute__((always_inline)) inline
static CacheEntry_t *get_cache_entry(RingBuf_t *r, enum CharacterType_t type)
{
    uintptr_t key = (uintptr_t) r | (type & 0x3);
    int set_idx = (int) ((key * GOLDEN_RATIIO_64) >> SHIFT_AMOUNT);
    CacheBucket_t *bucket = &cache_2way[set_idx & SET_MASK];

    for (uint8_t i = 0; i < WAYS; i++) {
        if (GET_PURE_RING(bucket->entries[i].r) == r) {
            return &bucket->entries[i];
        }
    }

    uint32_t evict_idx = bucket->replace_idx;
    bucket->replace_idx = (bucket->replace_idx + 1) & 1;
    CacheEntry_t *entry = &bucket->entries[evict_idx];
    entry->r = GET_PURE_RING(r);
    entry->local_head = atomic_load_explicit(&r->head_, memory_order_acquire);
    entry->local_tail = atomic_load_explicit(&r->tail_, memory_order_acquire);
    return entry;
}
