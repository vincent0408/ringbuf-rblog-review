
#include "NuCommon.h"

#ifndef _NUUTIL_H
#define _NUUTIL_H

#ifdef __cplusplus
extern "C" {
#endif

/* macro */
#define NU_ALIGN8(SZ) (((SZ) + 7) & ~7)
#define NU_RALIGN(SZ, N)  ( ((SZ) + ((N)-1)) & ~((N)-1) )
#define NU_LALIGN(SZ, N)  ( (SZ) & ~((N)-1) )
#define NU_RALIGN_PAGE(SZ)  ( ((SZ) + (getpagesize()-1)) & ~(getpagesize()-1) )
#define NU_LALIGN_PAGE(SZ)  ( (SZ) & ~(getpagesize()-1) )

/* gcc attribute 
 * -------------------------------*/

/* -------------------------------*/

/* inline function */
NU_ATTR_INLINE static inline 
size_t uint_floor_pow_of_two(size_t x) {
    size_t pow = 1;
    while (x >>= 1) { pow <<= 1; }
    return pow;
}

NU_ATTR_INLINE static inline 
size_t uint_ceil_pow_of_two(size_t x) {
    size_t pow = 2;
    while (x >>= 1) { pow <<= 1; }
    return pow;
}

NU_ATTR_INLINE static inline 
int uint_is_power_of_two (size_t  x) {
    return (x != 0) && ((x & (~x + 1)) == x);
}

NU_ATTR_INLINE static inline 
int mod_int (int x, int y) {
    int tmp = x & (y - 1);
    return (x < 0) ? ((tmp == 0) ? 0 : (tmp | ~(y - 1))) : tmp;
}

NU_ATTR_INLINE static inline 
long mod_long (long x, long y) {
    long tmp = x & (y - 1);
    return (x < 0) ? ((tmp == 0) ? 0 : (tmp | ~(y - 1))) : tmp;
}

/* single link list (LIFO)*/
typedef struct _base_single_node_t
{
    struct _base_single_node_t *next;
    struct _base_single_t      *list;
} base_single_node_t;

typedef struct _base_single_t
{
    struct _base_single_node_t *next;
    int                         cnt;
} base_single_t;

void base_single_node_init(base_single_node_t *pnode);
void base_single_init(base_single_t *plist);

NU_ATTR_INLINE static inline 
int base_single_insert(base_single_t *plist, base_single_node_t  *pnode)
{
    pnode->next = plist->next;
    plist->next = pnode;

    pnode->list = plist;

    return ++ (plist->cnt);
}

NU_ATTR_INLINE static inline 
int base_single_remove(base_single_t *plist, base_single_node_t **pnode)
{
    if (unlikely(!(plist->cnt))) {
        return NU_EMPTY;
	} else {
		(*pnode) = plist->next;
		plist->next = plist->next->next;
		return -- (plist->cnt);
	}
}

#define base_single_cnt(nusingle_list)          (nusingle_list)->cnt
#define base_single_node_next(nusingle_node)    (nusingle_node)->next
#define base_single_node_list(nusingle_node)    (nusingle_node)->list

/* double link list */
/* ----------------------------------------------------------- */
typedef struct _base_list_node_t
{
    struct _base_list_node_t *prev;
    struct _base_list_node_t *next;
    struct _base_list_t      *list;
} base_list_node_t;

typedef struct _base_list_t
{
    struct _base_list_node_t *head;
    struct _base_list_node_t *tail;
    int                       cnt;
} base_list_t;


void base_list_node_init(base_list_node_t *pnode);
void base_list_init(base_list_t *plist);

NU_ATTR_INLINE static inline 
int base_list_insert_head(base_list_t *plist, base_list_node_t *pnode) {
    pnode->list = plist;
    pnode->next = plist->head;
    pnode->prev = NULL;

    if(!(plist->cnt)) {
        plist->tail = pnode;
    } else {
        plist->head->prev = pnode;
    }

    plist->head = pnode;
    ++ (plist->cnt);

    return plist->cnt;
}

NU_ATTR_INLINE static inline 
int base_list_remove_head(base_list_t *plist, base_list_node_t **pnode) {
    if(unlikely(!(plist->cnt))) {
        return NU_EMPTY;
	} else {
		(*pnode) = plist->head;
		plist->head = plist->head->next;

		if(!(plist->head)) {
			plist->tail = NULL;
		} else {
			plist->head->prev = NULL;
		}

		-- (plist->cnt);
	}
    return plist->cnt;
}

NU_ATTR_INLINE static inline 
void *base_list_remove_head2(base_list_t *plist) {
    base_list_node_t    *pnode = NULL;
	return (base_list_remove_head(plist, &pnode) < 0) ? NULL : pnode;
}

NU_ATTR_INLINE static inline 
int base_list_insert_tail(base_list_t *plist, base_list_node_t *pnode) {
    pnode->list = plist;
    pnode->prev = plist->tail;
    pnode->next = NULL;

    if(!(plist->cnt)) {
        plist->head = pnode;
    } else {
        plist->tail->next = pnode;
    }
    
    plist->tail = pnode;

    ++ (plist->cnt);

    return plist->cnt;
}

NU_ATTR_INLINE static inline 
int base_list_remove_tail(base_list_t *plist, base_list_node_t **pnode) {
    if(unlikely(!(plist->cnt))) {
        return NU_EMPTY;
    } else {
		(*pnode) = plist->tail;

		plist->tail = plist->tail->prev;

		if(!(plist->tail)) {
			plist->head = NULL;
		} else {
			plist->tail->next = NULL;
		}

		-- (plist->cnt);
	}

    return plist->cnt;
}

NU_ATTR_INLINE static inline 
int base_list_remove_node(base_list_node_t *pnode) {
    base_list_t *plist = pnode->list;

    if(unlikely(!plist)) {
        return NU_FAIL;
	} else {
		if(!(pnode->prev)) {
			plist->head = pnode->next;
		} else {
			pnode->prev->next = pnode->next;
		}

		if(!(pnode->next)) {
			plist->tail = pnode->prev;
		} else {
			pnode->next->prev = pnode->prev;
		}

		-- (plist->cnt);
	}
    return plist->cnt;
}

NU_ATTR_INLINE static inline 
int base_list_transfer_head(base_list_t *psrc, base_list_t *pdes) {
    if(unlikely(!(psrc->cnt))) {
        return NU_EMPTY;
    }

    if(!(pdes->cnt)) {
        memcpy(pdes, psrc, sizeof(base_list_t));
    } else {
        pdes->head->prev = psrc->tail;
        psrc->tail->next = pdes->head;

        pdes->head = psrc->head;
        pdes->cnt += psrc->cnt;
    }

    base_list_init(psrc);

    return pdes->cnt;
}

NU_ATTR_INLINE static inline 
int base_list_transfer_tail(base_list_t *psrc, base_list_t *pdes)
{
    if(unlikely(!(psrc->cnt))) {
        return NU_EMPTY;
    }

    if(!(pdes->cnt)) {
        memcpy(pdes, psrc, sizeof(base_list_t));
    } else {
        pdes->tail->next = psrc->head;
        psrc->head->prev = pdes->tail;

        pdes->tail = psrc->tail;
        pdes->cnt += psrc->cnt;
    }

    base_list_init(psrc);

    return pdes->cnt;
}

NU_ATTR_INLINE static inline 
int base_list_items_cnt(base_list_t *plist) {
    return plist->cnt;  
}

#define base_list_get_head(plist)   (plist)->head
#define base_list_get_tail(plist)   (plist)->tail
#define base_list_node_next(pNode)  (pNode)->next
#define base_list_node_prev(pNode)  (pNode)->prev
#define base_list_get_list(pNode)   (pNode)->list

/* vector (LIFO) */
/* ----------------------------------------------------------- */
typedef struct _base_vector_t
{
    const void  **items;
    const void  **current;
    int         num;
    int         anum;
} base_vector_t;

int base_vector_init(base_vector_t *pvec, int num);
int base_vector_new(base_vector_t **pvec, int num);
void base_vector_destroy(base_vector_t *pvec);
void base_vector_free(base_vector_t *pvec);
void base_vector_clear(base_vector_t *pvec);

#if 0
int base_vector_push(base_vector_t *pvec, const void *pdata);
int base_vector_pop(base_vector_t *pvec, void **pdata);
void base_vector_foreach(base_vector_t *pvec, NuEventFn fn);
int base_vector_foreach2(base_vector_t *pvec, int (*Fn)(void *item, void *argu), void *argu);
#endif

NU_ATTR_INLINE static inline 
int base_vector_push(base_vector_t *pvec, const void *pdata)
{
    if(unlikely(pvec->num >= pvec->anum)) { /* expand */
		// avoid fortify complain, use malloc + memcpy + free replace realloc 
        //pvec->items = (const void **)realloc(pvec->items, sizeof(const void *) * ((pvec->anum * 2) + 2));
        //if(pvec->items == NULL) {
        //    return NU_MALLOC_FAIL;
        //}

		const void **ptr = (const void **)malloc(sizeof(const void *) * ((pvec->anum * 2) + 2));
        if(ptr == NULL) {
            return NU_MALLOC_FAIL;
		} else { 
			memcpy(ptr, pvec->items, sizeof(const void *) * (pvec->anum + 2));
			free(pvec->items);
			pvec->items = ptr;
		}

        pvec->anum *= 2;
        pvec->current = pvec->items + 1 + pvec->num;
	} 
	*(pvec->current) = pdata;
	++ pvec->current;

    return (pvec->num) ++;
}

NU_ATTR_INLINE static inline 
int base_vector_pop(base_vector_t *pvec, void **pdata)
{
    if(unlikely(!(pvec->num))) {
        return NU_EMPTY;
	} else {
		*pdata = (void *)(*(--(pvec->current)));
		return -- (pvec->num);
	}
}

NU_ATTR_INLINE static inline 
const void *base_vector_change_by_index(base_vector_t *pvec, int idx, const void *pdata)
{
	int         index = idx + 1;
    const void  *ptmp = pvec->items[index];

    pvec->items[index] = pdata;

    return ptmp;
}

#define base_vector_get_by_index(nuvec_pvec, nu_idx)    ((nuvec_pvec)->items[((nu_idx) + 1)])
#define base_vector_get_cnt(nuvec_pvec)                 (nuvec_pvec)->num
#define base_vector_sort(nuvec_pvec, sort_fn)           qsort(((nuvec_pvec)->items + 1), (nuvec_pvec)->num, sizeof(void *), (sort_fn));

const void *base_vector_change_by_index(base_vector_t *pvec, int idx, const void *pdata);

typedef void**  base_vector_it;
#define base_vector_it_set(it, vec)     (it)=(void **)((vec)->items + 1)
#define base_vector_it_setend(it, vec)  (it)=(void **)((vec)->current - 1)
#define base_vector_it_begin(vec)       (void **)((vec)->items)
#define base_vector_it_end(vec)         (void **)((vec)->current)
#define base_vector_it_next(it)         ++(it)
#define base_vector_it_prev(it)         --(it)

NU_ATTR_INLINE static inline 
void base_vector_foreach(base_vector_t *pvec, NuEventFn fn)
{
    base_vector_it  VecIt;

    base_vector_it_set(VecIt, pvec);
    while(VecIt != base_vector_it_end(pvec)) {
        fn(*VecIt);
        ++ VecIt;
    }

    return;
}

NU_ATTR_INLINE static inline 
int base_vector_foreach2(base_vector_t *pvec, int (*Fn)(void *item, void *argu), void *argu)
{
    base_vector_it  VecIt;

    base_vector_it_set(VecIt, pvec);
    while(VecIt != base_vector_it_end(pvec)) {
        if (Fn(*VecIt, argu) == NU_FAIL) {
			return NU_FAIL;
		}

        ++ VecIt;
    }

	return NU_OK;
}

typedef struct _base_ring_node_t
{
    struct _base_ring_node_t    *next;
} base_ring_node_t;

typedef struct _base_ring_t
{
    int                 cnt;
    base_ring_node_t    *head;
    base_ring_node_t    *tail;
} base_ring_t;

void base_ring_node_init(base_ring_node_t *pnode);
void base_ring_init(base_ring_t *pring);

#if 0
int base_ring_insert_head(base_ring_t *pring, base_ring_node_t *pnode);
int base_ring_insert_tail(base_ring_t *pring, base_ring_node_t *pnode);
int base_ring_remove_head(base_ring_t *pring, base_ring_node_t **pnode);
#endif
NU_ATTR_INLINE static inline 
int base_ring_insert_head(base_ring_t *pring, base_ring_node_t *pnode)
{
    if(!(pring->head)) {
        pring->head = pring->tail = pnode;
        pnode->next = pnode;
    } else {
        pnode->next = pring->head;
        pring->tail->next = pnode;
        pring->head = pnode;
    }

    return ++ (pring->cnt);
}

NU_ATTR_INLINE static inline 
int base_ring_insert_tail(base_ring_t *pring, base_ring_node_t *pnode)
{
    if(!(pring->tail)) {
        pring->head = pring->tail = pnode;
        pnode->next = pnode;
    } else {
        pnode->next = pring->head;
        pring->tail->next = pnode;
        pring->tail = pnode;
    }

    return ++ (pring->cnt);
}

NU_ATTR_INLINE static inline 
int base_ring_remove_head(base_ring_t *pring, base_ring_node_t **pnode)
{
    if(unlikely(!(pring->head))) {
        return NU_EMPTY;
    } else {
		*pnode = pring->head;
		if(pring->head == pring->tail) {
			pring->head = pring->tail = NULL;
		} else {
			pring->head = pring->tail->next = pring->head->next;
		}

		return -- (pring->cnt);
	}
}

#define base_ring_cnt(pring)        (pring)->cnt
#define base_ring_head(pring)       (pring)->head
#define base_ring_tail(pring)       (pring)->tail
#define base_ring_node_next(pnode)  (pnode)->next

#ifdef __cplusplus
}
#endif

#endif /* _NUUTIL_H */

