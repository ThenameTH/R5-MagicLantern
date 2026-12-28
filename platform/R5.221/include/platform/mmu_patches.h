#ifndef __PLATFORM_MMU_PATCHES_H__
#define __PLATFORM_MMU_PATCHES_H__

#include "patch.h"

/*
 * R5 2.2.1 early/normal MMU patch tables.
 *
 * This platform was copied from R6.190. The R6 patch entries use R6 ROM
 * addresses (for example the CC dial judge at 0xE02EBBA6), so they MUST NOT
 * be applied to an R5 image. Keep the four tables empty until each R5 2.2.1
 * patch address and original instruction bytes have been independently
 * verified. This keeps patch_mmu.c compiling without importing R6 hooks.
 */
#if CONFIG_FW_VERSION != 221
#error "platform/R5.221/include/platform/mmu_patches.h is only for EOS R5 firmware 2.2.1"
#endif

struct patch early_data_patches[] =
{
};

struct patch normal_data_patches[] =
{
};

struct function_hook_patch early_code_patches[] =
{
};

struct function_hook_patch normal_code_patches[] =
{
};

#endif /* __PLATFORM_MMU_PATCHES_H__ */
