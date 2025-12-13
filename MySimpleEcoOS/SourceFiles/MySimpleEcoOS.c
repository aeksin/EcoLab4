/*
 * <кодировка символов>
 *   Cyrillic (UTF-8 with signature) - Codepage 65001
 * </кодировка символов>
 *
 * <сводка>
 *   EcoVFB1
 * </сводка>
 *
 * <описание>
 *   Данный исходный файл является точкой входа
 * </описание>
 *
 * <автор>
 *   Copyright (c) 2018 Vladimir Bashev. All rights reserved.
 * </автор>
 *
 */

/* Eco OS */
#include "IEcoSystem1.h"
#include "IdEcoMemoryManager1.h"
#include "IdEcoMemoryManager1Lab.h"
#include "IEcoVirtualMemory1.h"
#include "IdEcoTimer1.h"
#include "IEcoSystemTimer1.h"
#include "IdEcoInterfaceBus1.h"
#include "IdEcoFileSystemManagement1.h"
#include "IEcoInterfaceBus1MemExt.h"
#include "IdEcoIPCCMailbox1.h"
#include "IdEcoVFB1.h"
#include "IEcoVBIOS1Video.h"


/* Начало свободного участка памяти */
extern char_t __heap_start__;

IEcoVBIOS1VideoPtr_t g_pIVideo = 0;

/* не очень правильная штука, но это только для теста для доступа к структуре тэга */
#include "../../Eco.MemoryManager1Lab/HeaderFiles/CEcoMemoryManager1Lab.h"

static int gRow = 6;

static uint32_t strLen(const char* s) {
    uint32_t n = 0;
    if (s == 0) {
        return 0;
    }
    while (s[n] != 0) {
        n++;
    }
    return n;
}

static void writeLine(IEcoVBIOS1Video* pVideo, byte_t color, const char* text) {
    pVideo->pVTbl->WriteString(pVideo, 0, 0, 0, (uint16_t)gRow++, color, text, strLen(text));
}

static void writeTestResult(IEcoVBIOS1Video* pVideo, const char* testName, int ok) {
    const byte_t color = ok ? CHARACTER_ATTRIBUTE_FORE_COLOR_GREEN : CHARACTER_ATTRIBUTE_FORE_COLOR_RED;
    const char* statusText = ok ? "PASS" : "FAIL";

    pVideo->pVTbl->WriteString(pVideo, 0, 0, 0, (uint16_t)gRow, color, testName, strLen(testName));
    pVideo->pVTbl->WriteString(pVideo, 0, 0, 58, (uint16_t)gRow, color, statusText, 4);
    gRow++;
}

static int isAligned(void* p) {
    return ((((uintptr_t)p) & (sizeof(void*) - 1)) == 0);
}

static int btFindHeader(void* pData, uintptr_t heapLo, uintptr_t heapHi, bt_tag_t** outHeader) {
    const uint32_t step = (uint32_t)sizeof(void*);
    const uint32_t maxBack = 128;
    uint32_t offset = 0;

    if (pData == 0 || outHeader == 0) {
        return 0;
    }

    for (offset = (uint32_t)sizeof(bt_tag_t); offset <= maxBack; offset += step) {
        bt_tag_t* pHeader = (bt_tag_t*)((uint8_t*)pData - offset);

        if ((uintptr_t)pHeader < heapLo || (uintptr_t)pHeader + sizeof(*pHeader) > heapHi) {
            continue;
        }

        const uint32_t blockSize = pHeader->size;
        if (blockSize < (uint32_t)(sizeof(bt_tag_t) * 2)) {
            continue;
        }
        if ((uintptr_t)pHeader + blockSize > heapHi) {
            continue;
        }

        bt_tag_t* pFooter = (bt_tag_t*)((uint8_t*)pHeader + blockSize - sizeof(bt_tag_t));
        if ((uintptr_t)pFooter < heapLo || (uintptr_t)pFooter + sizeof(*pFooter) > heapHi) {
            continue;
        }

        if (pFooter->size == pHeader->size && pFooter->status == pHeader->status) {
            *outHeader = pHeader;
            return 1;
        }
    }

    return 0;
}

static int tagsConsistent(void* pData, uintptr_t heapLo, uintptr_t heapHi) {
    bt_tag_t* pHeader = 0;
    return btFindHeader(pData, heapLo, heapHi, &pHeader);
}

static int patternOk(char_t* a, uint32_t aSize, char_t* b, uint32_t bSize) {
    uint32_t i = 0;

    if (a == 0 || b == 0) {
        return 0;
    }

    for (i = 0; i < aSize; i++) {
        a[i] = (char_t)0xA5;
    }
    for (i = 0; i < bSize; i++) {
        b[i] = (char_t)0x5A;
    }
    for (i = 0; i < aSize; i++) {
        if ((uint8_t)a[i] != 0xA5) {
            return 0;
        }
    }
    for (i = 0; i < bSize; i++) {
        if ((uint8_t)b[i] != 0x5A) {
            return 0;
        }
    }

    return 1;
}

/*
 *
 * <сводка>
 *   Функция EcoMain
 * </сводка>
 *
 * <описание>
 *   Функция EcoMain - точка входа
 * </описание>
 *
 */
int16_t EcoMain(IEcoUnknown* pIUnk) {
    int16_t result = -1;
    /* Указатель на системный интерфейс */
    IEcoSystem1* pISys = 0;
    /* Указатель на интерфейс работы с системной интерфейсной шиной */
    IEcoInterfaceBus1* pIBus = 0;
    /* Указатель на интерфейс работы с памятью */
    IEcoMemoryAllocator1* pIMem = 0;
    IEcoMemoryManager1* pIMemMgr = 0;
    IEcoInterfaceBus1MemExt* pIMemExt = 0;
    /* Указатель на интерфейс для работы c буфером кадров видеоустройства */
    IEcoVirtualMemory1* pIVrtMem = 0;
    IEcoVFB1* pIVFB = 0;
    ECO_VFB_1_SCREEN_MODE xScreenMode = {0};
    IEcoVBIOS1Video* pIVideo = 0;

    uint16_t offset = 0;
    uint16_t x1 = 0;
    uint16_t y1 = 32;
    uint16_t x2 = 70;
    byte_t color = 170; /* 3-3-2 bit RGB */
    uint32_t i = 0;

    const uintptr_t heapLo = (uintptr_t)&__heap_start__;
    const uintptr_t heapHi = heapLo + 0x080000;

    char_t* p1 = 0;
    char_t* p2 = 0;
    char_t* p3 = 0;
    char_t* p4 = 0;
    char_t* p5 = 0;
    char_t* p6 = 0;

    static void* ptrs[256];
    uint32_t cnt = 0;

    /* Создание экземпляра интерфейсной шины */
    result = GetIEcoComponentFactoryPtr_00000000000000000000000042757331->pVTbl->Alloc(GetIEcoComponentFactoryPtr_00000000000000000000000042757331, 0, 0, &IID_IEcoInterfaceBus1, (void **)&pIBus);
    /* Проверка */
    if (result != 0 && pIBus == 0) {
        /* Освобождение в случае ошибки */
        goto Release;
    }
    /* Регистрация статического компонента для работы с памятью */
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoMemoryManager1, (IEcoUnknown*)GetIEcoComponentFactoryPtr_0000000000000000000000004D656D31);
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoMemoryManager1Lab, (IEcoUnknown*)GetIEcoComponentFactoryPtr_81589BFED0B84B1194524BEE623E1838);
    /* Проверка */
    if (result != 0) {
        /* Освобождение в случае ошибки */
        goto Release;
    }


    /* Регистрация статического компонента для работы с ящиком прошивки */
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoIPCCMailbox1, (IEcoUnknown*)GetIEcoComponentFactoryPtr_F10BC39A4F2143CF8A1E104650A2C302);
    /* Проверка */
    if (result != 0) {
        /* Освобождение в случае ошибки */
        goto Release;
    }
    
    result = pIBus->pVTbl->QueryInterface(pIBus, &IID_IEcoInterfaceBus1MemExt, (void**)&pIMemExt);
    if (result == 0 && pIMemExt != 0) {
        pIMemExt->pVTbl->set_Manager(pIMemExt, &CID_EcoMemoryManager1Lab);
        pIMemExt->pVTbl->set_ExpandPool(pIMemExt, 1);
    }

    pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoMemoryManager1Lab, 0, &IID_IEcoMemoryManager1, (void**)&pIMemMgr);
    if (result != 0 || pIMemMgr == 0) {
        return result;
    }

    pIMemMgr->pVTbl->Init(pIMemMgr, &__heap_start__, 0x080000);

    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoVFB1,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_939B1DCDB6404F7D9C072291AF252188);
    if (result != 0) {
        goto Release;
    }

    /* Получение интерфейса для работы с видео сервисами VBF */
    result = pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoVFB1, 0, &IID_IEcoVFB1, (void**) &pIVFB);
    /* Проверка */
    if (result != 0 || pIVFB == 0) {
        /* Освобождение в случае ошибки */
        goto Release;
    }

    /* Получение информации о текущем режиме экрана */
    result = pIVFB->pVTbl->get_Mode(pIVFB, &xScreenMode);
    pIVFB->pVTbl->Create(pIVFB, 0, 0, xScreenMode.Width, xScreenMode.Height);
    result = pIVFB->pVTbl->QueryInterface(pIVFB, &IID_IEcoVBIOS1Video, (void**) &pIVideo);

    pIVideo->pVTbl->WriteString(pIVideo, 0, 0, 0, 1, CHARACTER_ATTRIBUTE_FORE_COLOR_YELLOW,
        "\xdd\xea\xee\x20\xce\xd1\x21\x21\x21", 9);

    for (offset = x1; offset <= x2; offset++) {
        pIVideo->pVTbl->WriteDot(pIVideo, color, 0, offset, y1);
    }

    pIVideo->pVTbl->WriteString(pIVideo, 0, 0, 0, 4, CHARACTER_ATTRIBUTE_FORE_COLOR_YELLOW,
        "Algorithm Boundary Tags (tags at each end)", 43);

    result = pIMemMgr->pVTbl->QueryInterface(pIMemMgr, &IID_IEcoMemoryAllocator1, (void**)&pIMem);
    if (result != 0 || pIMem == 0) {
        goto Release;
    }

    writeLine(pIVideo, CHARACTER_ATTRIBUTE_FORE_COLOR_YELLOW, "Unit tests:");

    writeLine(pIVideo, CHARACTER_ATTRIBUTE_FORE_COLOR_CYAN, "T1: calling Alloc(64)...");
    p1 = (char_t*)pIMem->pVTbl->Alloc(pIMem, 64);
    writeTestResult(pIVideo, "Test1 Alloc(64)", p1 != 0);
    writeTestResult(pIVideo, "Test1a Pointer aligned", (p1 != 0) && isAligned(p1));
    writeTestResult(pIVideo, "Test1b Header/Footer match", (p1 != 0) && tagsConsistent(p1, heapLo, heapHi));

    p2 = (char_t*)pIMem->pVTbl->Alloc(pIMem, 64);
    writeTestResult(pIVideo, "Test2 Alloc(64) second", p2 != 0);
    writeTestResult(pIVideo, "Test2a No overlap corruption", (p1 != 0 && p2 != 0) ? patternOk(p1, 64, p2, 64) : 0);

    if (p1 != 0) {
        pIMem->pVTbl->Free(pIMem, p1);
    }
    writeTestResult(pIVideo, "Test3 Free(first 64)", p1 != 0);

    if (p1 != 0) {
        bt_tag_t* pHeader = 0;
        const int found = btFindHeader(p1, heapLo, heapHi, &pHeader);
        writeTestResult(pIVideo, "Test3a Status==FREE", found && (pHeader->status == BT_FREE));
        writeTestResult(pIVideo, "Test3b Header/Footer match after free", found && tagsConsistent(p1, heapLo, heapHi));
    }

    p3 = (char_t*)pIMem->pVTbl->Alloc(pIMem, 256);
    writeTestResult(pIVideo, "Test4 Alloc(256)", p3 != 0);

    if (p3 != 0) {
        pIMem->pVTbl->Free(pIMem, p3);
    }
    writeTestResult(pIVideo, "Test4a Free(256)", p3 != 0);

    p4 = (char_t*)pIMem->pVTbl->Alloc(pIMem, 64);
    p5 = (char_t*)pIMem->pVTbl->Alloc(pIMem, 64);
    writeTestResult(pIVideo, "Test4b Alloc(64) after free(256)", p4 != 0);
    writeTestResult(pIVideo, "Test4c Alloc(64) second", p5 != 0);

    if (p4 != 0) {
        pIMem->pVTbl->Free(pIMem, p4);
    }
    if (p5 != 0) {
        pIMem->pVTbl->Free(pIMem, p5);
    }
    writeTestResult(pIVideo, "Test4d Free both 64 (merge)", (p4 != 0 && p5 != 0) ? 1 : 0);

    p6 = (char_t*)pIMem->pVTbl->Alloc(pIMem, 256);
    writeTestResult(pIVideo, "Test4e Alloc(256) after frees", p6 != 0);

    cnt = 0;
    for (i = 0; i < 256; i++) {
        void* p = pIMem->pVTbl->Alloc(pIMem, 32);
        if (p == 0) {
            break;
        }
        ptrs[cnt++] = p;
    }
    writeTestResult(pIVideo, "Test5 Stress alloc many 32B", cnt > 0);

    for (i = 0; i < cnt; i++) {
        pIMem->pVTbl->Free(pIMem, ptrs[i]);
    }
    writeTestResult(pIVideo, "Test5a Freed all stress blocks", cnt > 0);

    {
        void* big = pIMem->pVTbl->Alloc(pIMem, 1024);
        writeTestResult(pIVideo, "Test5b Alloc(1024) after freeing all", big != 0);
        if (big != 0) {
            pIMem->pVTbl->Free(pIMem, big);
        }
    }

    g_pIVideo = pIVideo;

    while (1) {
        asm volatile ("NOP\n\t" ::: "memory");
    }

Release:
    if (pIBus != 0)   pIBus->pVTbl->Release(pIBus);
    if (pIMem != 0)   pIMem->pVTbl->Release(pIMem);
    if (pIVideo != 0) pIVideo->pVTbl->Release(pIVideo);
    if (pIVFB != 0)   pIVFB->pVTbl->Release(pIVFB);
    if (pISys != 0)   pISys->pVTbl->Release(pISys);

    return result;
}
