// Streak — motion blur from optical flow (SmartFX, 8/16/32 bpc).

#pragma once

#ifndef STREAK_H
    #define STREAK_H

    #define PF_DEEP_COLOR_AWARE 1

    #include "AEConfig.h"

    #ifdef AE_OS_WIN
        #ifndef NOMINMAX
            #define NOMINMAX
        #endif
        #include <Windows.h>
    #endif

    #include "entry.h"
    #include "AE_Effect.h"
    #include "AE_EffectCB.h"
    #include "AE_Macros.h"
    #include "Param_Utils.h"
    #include "AE_EffectCBSuites.h"
    #include "AE_GeneralPlug.h"
    #include "AEGP_SuiteHandler.h"
    #include "AEFX_SuiteHelper.h"
    #include "Smart_Utils.h"

    #define SK_NAME "Makiblur"
    #define SK_MATCH_NAME "MG Streak"
    #define SK_CATEGORY "Makimchi"
    #define SK_SUPPORT_URL "https://example.com"

    #define MAJOR_VERSION 1
    #define MINOR_VERSION 0
    #define BUG_VERSION 0
    #define STAGE_VERSION PF_Stage_DEVELOP
    #define BUILD_VERSION 1

enum
{
    SK_INPUT = 0,
    SK_UI, // "Interface": Full | Minimal
    SK_SHUTTER,
    SK_SAMPLES,
    SK_QUALITY,
    SK_SMOOTHNESS,
    SK_MIN_MOTION,
    SK_SKIP_DUPES,
    SK_OUTPUT,
    SK_NUM_PARAMS
};

// Disk IDs must never change once the effect has been saved in a project.
enum
{
    SHUTTER_DISK_ID = 1,
    SAMPLES_DISK_ID,
    QUALITY_DISK_ID,
    SMOOTHNESS_DISK_ID,
    MIN_MOTION_DISK_ID,
    SKIP_DUPES_DISK_ID,
    OUTPUT_DISK_ID,
    UI_DISK_ID = 100
};

enum
{
    Quality_FAST = 1,
    Quality_NORMAL,
    Quality_BEST
};

enum
{
    Output_BLURRED = 1,
    Output_VECTORS
};

extern "C"
{
    DllExport PF_Err EffectMain(
        PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output, void* extra);
}

#endif // STREAK_H
