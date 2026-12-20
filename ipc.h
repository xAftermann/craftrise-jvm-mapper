#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#define NM_IPC_MAGIC   0x4E4D4150u
#define NM_IPC_VERSION 1u

#define NM_STATE_INIT    0
#define NM_STATE_RUNNING 1
#define NM_STATE_DONE    2
#define NM_STATE_ERROR  -1

typedef struct {
    uint32_t magic;
    uint32_t version;
    volatile LONG state;
    volatile LONG pct;

    wchar_t outDir[MAX_PATH];
    char stepText[128];
    char errText[256];

    int totalClasses;
    int craftriseClasses;
    int crsecondClasses;
    int mcClasses;
    int totalFields;
    int totalMethods;
    int srgEntries;
    int resolvedBlocks;

    char clsRoot[96];
    char clsMc[96];
    char clsPlayer[96];
    char clsWorld[96];
    char clsTimer[96];
    char clsTimerBox[96];
    char clsInv[96];
    char clsItemStack[96];
    char clsItem[96];
    char clsBlock[96];
    char clsChunk[96];
    char clsEbs[96];
    char clsAabb[96];
    char clsNetHandler[96];

    char fdMcPlayer[96];
    char fdMcWorld[96];
    char fdMcTimer[96];
    char fdMcRcd[96];
    char fdTimerSpeed[96];
    char fdTimerTps[96];
    char fdPlPosX[96];
    char fdPlYaw[96];
    char fdPlInv[96];
    char fdWorldPlayers[96];
    char fdChunkSections[96];
    char timerNote[192];
} NeptuneMapperIPC;
