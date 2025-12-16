/*
 * <кодировка символов>
 *   Cyrillic (UTF-8 with signature) - Codepage 65001
 * </кодировка символов>
 *
 * <сводка>
 *   IEcoMemoryAllocator1
 * </сводка>
 *
 * <описание>
 *   Данный исходный код описывает реализацию интерфейсов IEcoMemoryAllocator1
 * </описание>
 *
 * <автор>
 *   Copyright (c) 2016 Vladimir Bashev. All rights reserved.
 * </автор>
 *
 */

#include "IEcoSystem1.h"
#include "CEcoMemoryManager1Lab.h"
#include <stdint.h>
#include <stddef.h>

#define BT_ALIGN 16u
#define ALIGN_UP(x,a)   (((x) + ((a)-1)) & ~((a)-1))

#define TAG_SIZE   ((uint32_t)sizeof(bt_tag_t))
#define LINKS_SIZE ((uint32_t)sizeof(bt_links_t))

#define MIN_BLOCK_SIZE ((uint32_t)ALIGN_UP(TAG_SIZE + LINKS_SIZE + TAG_SIZE, BT_ALIGN))

static inline uint8_t* btAsU8(bt_tag_t* pBlock) {
    return (uint8_t*)pBlock;
}

static inline bt_tag_t* bt_footer(bt_tag_t* pBlock) {
    return (bt_tag_t*)(btAsU8(pBlock) + pBlock->size - TAG_SIZE);
}

static inline bt_tag_t* bt_next_phys(bt_tag_t* pBlock) {
    return (bt_tag_t*)(btAsU8(pBlock) + pBlock->size);
}

static inline bt_links_t* bt_links(bt_tag_t* pBlock) {
    return (bt_links_t*)(btAsU8(pBlock) + TAG_SIZE);
}

static inline void btClearLinks(bt_tag_t* pBlock) {
    bt_links_t* pLinks = bt_links(pBlock);
    pLinks->next_free = NULL;
    pLinks->prev_free = NULL;
}

static inline void bt_write_tags(bt_tag_t* pBlock, uint32_t blockSize, uint32_t blockStatus) {
    bt_tag_t* pFooter;

    pBlock->size = blockSize;
    pBlock->status = blockStatus;

    pFooter = bt_footer(pBlock);
    pFooter->size = blockSize;
    pFooter->status = blockStatus;
}

static void bt_freelist_remove(CEcoMemoryManager1Lab_623E1838* pCMe, bt_tag_t* pBlock) {
    bt_links_t* pLinks = bt_links(pBlock);
    bt_tag_t* pPrevFree = pLinks->prev_free;
    bt_tag_t* pNextFree = pLinks->next_free;

    if (pPrevFree != NULL) {
        bt_links(pPrevFree)->next_free = pNextFree;
    } else {
        pCMe->bt_free_head = pNextFree;
    }

    if (pNextFree != NULL) {
        bt_links(pNextFree)->prev_free = pPrevFree;
    }

    pLinks->next_free = NULL;
    pLinks->prev_free = NULL;
}

static void bt_freelist_push_front(CEcoMemoryManager1Lab_623E1838* pCMe, bt_tag_t* pBlock) {
    bt_tag_t* pOldHead = pCMe->bt_free_head;
    bt_links_t* pLinks = bt_links(pBlock);

    pLinks->prev_free = NULL;
    pLinks->next_free = pOldHead;

    if (pOldHead != NULL) {
        bt_links(pOldHead)->prev_free = pBlock;
    }

    pCMe->bt_free_head = pBlock;
}

static void bt_init(CEcoMemoryManager1Lab_623E1838* pCMe) {
    const uintptr_t heapStartAligned = (uintptr_t)ALIGN_UP((uintptr_t)pCMe->m_pHeapStart, BT_ALIGN);
    const uintptr_t heapEndAligned   = ((uintptr_t)pCMe->m_pHeapEnd) & ~((uintptr_t)(BT_ALIGN - 1));

    pCMe->bt_free_head = NULL;

    if (heapEndAligned <= heapStartAligned) {
        return;
    }

    uint32_t totalSize = (uint32_t)(heapEndAligned - heapStartAligned);
    totalSize = (uint32_t)ALIGN_UP(totalSize, BT_ALIGN);

    if (totalSize < MIN_BLOCK_SIZE) {
        return;
    }

    bt_tag_t* pFirstBlock = (bt_tag_t*)heapStartAligned;
    bt_write_tags(pFirstBlock, totalSize, BT_FREE);
    btClearLinks(pFirstBlock);

    pCMe->bt_free_head = pFirstBlock;
    pCMe->bt_initialized = 1;
}

static void* bt_alloc(CEcoMemoryManager1Lab_623E1838* pCMe, uint32_t requestSize) {
    if (!pCMe->bt_initialized) {
        bt_init(pCMe);
    }
    if (requestSize == 0) {
        return NULL;
    }

    uint32_t neededSize = (uint32_t)ALIGN_UP(TAG_SIZE + requestSize + TAG_SIZE, BT_ALIGN);
    if (neededSize < MIN_BLOCK_SIZE) {
        neededSize = MIN_BLOCK_SIZE;
    }

    bt_tag_t* pCurBlock = pCMe->bt_free_head;
    while (pCurBlock != NULL && pCurBlock->size < neededSize) {
        pCurBlock = bt_links(pCurBlock)->next_free;
    }
    if (pCurBlock == NULL) {
        return NULL;
    }

    bt_freelist_remove(pCMe, pCurBlock);

    const uint32_t remainderSize = pCurBlock->size - neededSize;

    if (remainderSize >= MIN_BLOCK_SIZE) {
        bt_tag_t* pRemainderBlock = (bt_tag_t*)(btAsU8(pCurBlock) + neededSize);

        bt_write_tags(pCurBlock, neededSize, BT_USED);
        bt_write_tags(pRemainderBlock, remainderSize, BT_FREE);

        btClearLinks(pRemainderBlock);
        bt_freelist_push_front(pCMe, pRemainderBlock);
    } else {
        
        bt_write_tags(pCurBlock, pCurBlock->size, BT_USED);
    }

    return (void*)(btAsU8(pCurBlock) + TAG_SIZE);
}

static bt_tag_t* bt_merge(CEcoMemoryManager1Lab_623E1838* pCMe, bt_tag_t* pBlock) {
    uint8_t* const heapLB = (uint8_t*)ALIGN_UP((uintptr_t)pCMe->m_pHeapStart, BT_ALIGN);
    uint8_t* const heapRB = (uint8_t*)(((uintptr_t)pCMe->m_pHeapEnd) & ~((uintptr_t)(BT_ALIGN - 1)));

    bt_tag_t* pNextBlock = bt_next_phys(pBlock);
    if ((uint8_t*)pNextBlock < heapRB && pNextBlock->status == BT_FREE) {
        bt_freelist_remove(pCMe, pNextBlock);
        bt_write_tags(pBlock, pBlock->size + pNextBlock->size, BT_FREE);
    }

    if ((uint8_t*)pBlock > heapLB + TAG_SIZE) {
        bt_tag_t* pPrevFooter = (bt_tag_t*)(btAsU8(pBlock) - TAG_SIZE);
        const uint32_t prevSize = pPrevFooter->size;
        bt_tag_t* pPrevBlock = (bt_tag_t*)(btAsU8(pBlock) - prevSize);

        if ((uint8_t*)pPrevBlock >= heapLB && pPrevBlock->status == BT_FREE) {
            bt_freelist_remove(pCMe, pPrevBlock);
            bt_write_tags(pPrevBlock, pPrevBlock->size + pBlock->size, BT_FREE);
            pBlock = pPrevBlock;
        }
    }

    return pBlock;
}

static void bt_free(CEcoMemoryManager1Lab_623E1838* pCMe, void* pData) {
    if (pData == NULL) {
        return;
    }
    if (!pCMe->bt_initialized) {
        bt_init(pCMe);
    }

    bt_tag_t* pBlock = (bt_tag_t*)((uint8_t*)pData - TAG_SIZE);

    bt_write_tags(pBlock, pBlock->size, BT_FREE);
    btClearLinks(pBlock);

    pBlock = bt_merge(pCMe, pBlock);
    bt_freelist_push_front(pCMe, pBlock);
}

/*
 *
 * <сводка>
 *   Функция QueryInterface
 * </сводка>
 *
 * <описание>
 *   Функция QueryInterface для интерфейса IEcoMemoryAllocator1
 * </описание>
 *
 */
int16_t ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_QueryInterface(/* in */ IEcoMemoryAllocator1Ptr_t me, /* in */ const UGUID* riid, /* out */ voidptr_t* ppv) {
    CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));

    if (me == 0 || ppv == 0) {
        return ERR_ECO_POINTER;
    }

    /* Проверка и получение запрошенного интерфейса */
    if ( IsEqualUGUID(riid, &IID_IEcoMemoryManager1) ) {
        *ppv = &pCMe->m_pVTblIMgr;
        pCMe->m_pVTblIMgr->AddRef((IEcoMemoryManager1*)pCMe);
    }
    else if ( IsEqualUGUID(riid, &IID_IEcoMemoryAllocator1) ) {
        *ppv = &pCMe->m_pVTblIMem;
        pCMe->m_pVTblIMgr->AddRef((IEcoMemoryManager1*)pCMe);
    }
    else if ( IsEqualUGUID(riid, &IID_IEcoVirtualMemory1) ) {
        *ppv = &pCMe->m_pVTblIVirtual;
        pCMe->m_pVTblIMgr->AddRef((IEcoMemoryManager1*)pCMe);
    }
    else if ( IsEqualUGUID(riid, &IID_IEcoUnknown) ) {
        *ppv = &pCMe->m_pVTblIMgr;
        pCMe->m_pVTblIMgr->AddRef((IEcoMemoryManager1*)pCMe);
    }
    else {
        *ppv = 0;
        return ERR_ECO_NOINTERFACE;
    }

    return ERR_ECO_SUCCESES;
}

/*
 *
 * <сводка>
 *   Функция AddRef
 * </сводка>
 *
 * <описание>
 *   Функция AddRef для интерфейса IEcoMemoryAllocator1
 * </описание>
 *
 */
uint32_t ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_AddRef(/* in */ IEcoMemoryAllocator1Ptr_t me) {
    CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));

    if (me == 0 ) {
        return -1;
    }

    return atomicincrement_int32_t(&pCMe->m_cRef);
}

/*
 *
 * <сводка>
 *   Функция Release
 * </сводка>
 *
 * <описание>
 *   Функция Release для интерфейса IEcoMemoryAllocator1
 * </описание>
 *
 */
uint32_t ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Release(/* in */ IEcoMemoryAllocator1Ptr_t me) {
    CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));

    if (me == 0 ) {
        return -1;
    }

    /* Уменьшение счетчика ссылок на компонент */
    atomicdecrement_int32_t(&pCMe->m_cRef);

    /* В случае обнуления счетчика, освобождение данных экземпляра */
    if ( pCMe->m_cRef == 0 ) {
        deleteCEcoMemoryManager1Lab_623E1838((IEcoMemoryManager1*)pCMe);
        return 0;
    }
    return pCMe->m_cRef;
}

/*
 *
 * <сводка>
 *   Функция Alloc
 * </сводка>
 *
 * <описание>
 *   Функция
 * </описание>
 *
 */
void* ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Alloc(IEcoMemoryAllocator1Ptr_t me, uint32_t size) {

    CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));
    if (pCMe->bt_initialized == 0) {
    bt_init(pCMe);
    }
    return bt_alloc(pCMe, size);
}

/*
 *
 * <сводка>
 *   Функция Free
 * </сводка>
 *
 * <описание>
 *   Функция
 * </описание>
 *
 */
void ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Free(IEcoMemoryAllocator1Ptr_t me, voidptr_t pv) {

    CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));
    if (pCMe->bt_initialized == 0) {
    bt_init(pCMe);
    }
    bt_free(pCMe, pv);
}

/*
 *
 * <сводка>
 *   Функция Realloc
 * </сводка>
 *
 * <описание>
 *   Функция
 * </описание>
 *
 */
void* ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Realloc(/* in */ IEcoMemoryAllocator1Ptr_t me, /* in */ voidptr_t pv, /* in */ uint32_t size) {
    CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));

    if (me == 0) {
        return 0;
    }

    if (pv == 0) {
        return CEcoMemoryAllocator1Lab_623E1838_Alloc(me, size);
    }

    if (size == 0) {
        CEcoMemoryAllocator1Lab_623E1838_Free(me, pv);
        return 0;
    }

    if (pCMe->bt_initialized == 0) {
        bt_init(pCMe);
    }

    bt_tag_t* pBlock = (bt_tag_t*)((uint8_t*)pv - TAG_SIZE);
    uint32_t oldDataSize = 0;

    if (pBlock->size > (TAG_SIZE + TAG_SIZE)) {
        oldDataSize = pBlock->size - TAG_SIZE - TAG_SIZE;
    }

    if (oldDataSize >= size) {
        return pv;
    }

    void* pNew = bt_alloc(pCMe, size);
    if (pNew == 0) {
        return 0;
    }

    {
        uint8_t* d = (uint8_t*)pNew;
        uint8_t* s = (uint8_t*)pv;
        uint32_t n = oldDataSize;
        uint32_t i = 0;

        for (i = 0; i < n; ++i) {
            d[i] = s[i];
        }
    }

    bt_free(pCMe, pv);
    return pNew;
}

/*
 *
 * <сводка>
 *   Функция Copy
 * </сводка>
 *
 * <описание>
 *   Функция
 * </описание>
 *
 */
void* ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Copy(/* in */ IEcoMemoryAllocator1Ptr_t me, /* in */ voidptr_t pvDst, /* in */ voidptr_t pvSrc, /* in */ uint32_t size) {
    /*CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));*/

    if (pvDst == 0 || pvSrc == 0) {
        return 0;
    }

    if (size == 0 || pvDst == pvSrc) {
        return pvDst;
    }

    {
        uint8_t* d = (uint8_t*)pvDst;
        uint8_t* s = (uint8_t*)pvSrc;
        uint32_t i = 0;

        if (d < s || d >= (s + size)) {
            for (i = 0; i < size; ++i) {
                d[i] = s[i];
            }
        } else {
            for (i = size; i > 0; --i) {
                d[i - 1] = s[i - 1];
            }
        }
    }

    return pvDst;
}
/*
 *
 * <сводка>
 *   Функция Fill
 * </сводка>
 *
 * <описание>
 *   Функция
 * </описание>
 *
 */
void* ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Fill(/* in */ IEcoMemoryAllocator1Ptr_t me, /* in */ voidptr_t pvDst, /* in */ char_t Fill, /* in */ uint32_t size) {
    /*CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));*/

    if (pvDst == 0) {
        return 0;
    }

    if (size == 0) {
        return pvDst;
    }

    {
        uint8_t* d = (uint8_t*)pvDst;
        uint8_t v = (uint8_t)Fill;
        uint32_t i = 0;

        for (i = 0; i < size; ++i) {
            d[i] = v;
        }
    }

    return pvDst;
}

/*
 *
 * <сводка>
 *   Функция Compare
 * </сводка>
 *
 * <описание>
 *   Функция
 * </описание>
 *
 */
int16_t ECOCALLMETHOD CEcoMemoryAllocator1Lab_623E1838_Compare(/* in */ IEcoMemoryAllocator1Ptr_t me, /* in */ voidptr_t pv1, /* in */ voidptr_t pv2, /* in */ uint32_t size) {
    /*CEcoMemoryManager1Lab_623E1838* pCMe = (CEcoMemoryManager1Lab_623E1838*)((uint64_t)me - sizeof(voidptr_t));*/

    if (size == 0) {
        return 0;
    }

    if (pv1 == 0 || pv2 == 0) {
        return -1;
    }

    {
        const uint8_t* a = (const uint8_t*)pv1;
        const uint8_t* b = (const uint8_t*)pv2;
        uint32_t i = 0;

        for (i = 0; i < size; ++i) {
            if (a[i] != b[i]) {
                return (a[i] < b[i]) ? (int16_t)-1 : (int16_t)1;
            }
        }
    }

    return 0;
}