/* EOS R5 firmware 2.2.1 function address table.
 * All active THUMB_FN entries and the single ARM32_FN (memcpy_dryos) use
 * R5 2.2.1 addresses. RAM entries are populated by firmware_entry at startup.
 */
/** \file
 * Entry points into the firmware image.
 *
 * These are the functions that we can call from our tasks
 * in the Canon EOS R5 firmware 2.2.1
 *
 */
/*
 * Copyright (C) 2026 Magic Lantern Team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor,
 * Boston, MA  02110-1301, USA.
 */

#include <stub.h>

/* All functions are Thumb, except memcpy_dryos (ARM). */


/** Startup **/
NSTUB(MAIN_FIRMWARE_ADDR, firmware_entry)                 // also known as 2nd stage loader, boot2 or DryOS loader
THUMB_FN(0xe0808e40,  dcache_clean)                       // call from firmware_entry() at 0xE0100058 / 0xE010008E; loop with MCR p15 c7,c10,1; DSB
THUMB_FN(0xe0808f14,  icache_invalidate)                  // call from firmware_entry() at 0xE0100062 / 0xE0100098; loop with MCR p15 c7,c5,1; c7,c1,6; c7,c1,0; ISB
THUMB_FN(0xe0157f36,  dcache_clean_multicore)             // PL310 clean by PA: each 32-byte line to 0xC11007B0, then cache sync 0xC1100730. Same code as the bootloader's 0xE000D870, which its MMU table copy (0xE000D75C) calls after dcache_clean
THUMB_FN(0xe01000ec,  cstart)                             // call from firmware_entry() at 0xE0100022 (via BR_BR_CSTART); calls bzero32 and create_init_task(..., init_task, ...)
THUMB_FN(0xe080b0ec,  bzero32)                            // call from cstart() at 0xE0100138; zeros out a data structure
THUMB_FN(0xe027dc78,  create_init_task)                   // call from cstart() at 0xE010019A only on core0; low-level DryOS initialization
THUMB_FN(0xe010021e,  init_task)                          // 2nd param to create_init_task() (0xE010021F); USER_MEM size checking, dmSetup, termDriverInit...

/** Startup - Digic X specials **/
THUMB_FN(0xe0005b78,  fixup_boot_memory)                  // called from 1st stage loader main 0xE000590E just before boot decision; reloads "CMIF" CamIF core blobs (ROM 0xE3E40000) via DMA

/** Tasks **/
DATA_PTR(    0x1010,  current_interrupt)                  // R5 2.2.1 exception handler 0xE010C706 reads [0x1000+0x10] as the vector ID; early init 0xE01001E4 clears it
DATA_PTR(    0x1028,  current_task)                       // R5 2.2.1 scheduler 0xE07EF76C / 0xE07EFF44 uses [0x1000+0x28]; 0xE07EF798 stores the new task there
DATA_PTR(    0x4100,  task_max)                           // R5 2.2.1 SysConfig/task code 0xE027DD1A, 0xE01C1F96 and 0xE0349ABC read [0x4100]
THUMB_FN(0xe07f1702,  msleep)                             // SystemIF::KerSys.c; registered as eventproc "SleepTask" (0xE011271A)
THUMB_FN(0xe07e706e,  task_create)                        // SystemIF::KerTask.c; used to start TaskMain (0xE0100B46), GuiMainTask (0xE04DE4C6); exposed directly as task_create since R5.221 no longer uses the R6.190 override wrapper
THUMB_FN(0xe07e7286,  task_create_ex)                     // SystemIF::KerTask.c; as task_create, plus a 6th arg: the CPU (asserts if > 1). Called from 0xE025CE20, 0xE07D5C48, 0xE07DAB36
THUMB_FN(0xe047e974,  create_task_internal)               // (entry, arg, stack, stack_size, prio, flags, name) -> id or -1, called by _task_create (0xE07B93F8, stack 0); a caller's stack is used as is (0xE011E966), 0 = from the DryOS pool (TCB+0x4A bit 7)
THUMB_FN(0xe047ea9e,  start_task_internal)                // (id), called by _task_create (0xE07B9404) after create_task_internal
THUMB_FN(0xe011f84e,  dryos_task_by_id)                   // (id) -> task struct, 0 when that task has ended: whole id (with its generation) at +0x40, slot not free (+0x49 != 0xFF)

/** File I/O **/
THUMB_FN(0xe07e1e4a,  _FIO_OpenFile)                      // Storage::Storage.c Open
THUMB_FN(0xe07e1f0a,  _FIO_CreateFile)                    // Storage::Storage.c Create
THUMB_FN(0xe07e207c,  _FIO_RemoveFile)                    // Storage::Storage.c Remove
THUMB_FN(0xe07e2110,  _FIO_ReadFile)                      // Storage::Storage.c Read
THUMB_FN(0xe07e2532,  FIO_SeekSkipFile)                   // Storage::Storage.c Search
THUMB_FN(0xe07e25f8,  _FIO_WriteFile)                     // Storage::Storage.c Write
THUMB_FN(0xe07e2d6e,  FIO_CloseFile)                      // Storage::Storage.c Close
THUMB_FN(0xe07e2f86,  _FIO_GetFileSize64)                 // Storage::Storage.c AcqSize
THUMB_FN(0xe07e39b8,  _FIO_RenameFile)                    // Storage::Storage.c Rename
THUMB_FN(0xe07e3ddc,  _FIO_CreateDirectory)               // Storage::Storage.c CreateDir
THUMB_FN(0xe07e40ee,  FIO_Flush)                          // Storage::Storage.c Flush
THUMB_FN(0xe07e42d0,  _FIO_FindFirstEx)                   // Storage::Storage.c FirstEnt
THUMB_FN(0xe07e43e0,  FIO_FindNextEx)                     // Storage::Storage.c NextEnt
THUMB_FN(0xe07e44a0,  FIO_FindClose)                      // Storage::Storage.c CloseEnt

/** Canon's file manager (catalog-aware, by object handle) **/
THUMB_FN(0xe0a047ea,  FM_RemoveFile)                      // FileMgr::FileMgr.c "RemoveFile"; (handle, cbr, ctx), async job; used by DlgPlayErase (0xE05553C0) and PTP DeleteObject (0xE067E5DC)
THUMB_FN(0xe079aff8,  FM_IsThereHandle)                   // FileMgr::FileMgr.c "IsThereHandle"; (handle), sync: catalog lock + _FC_IsThereHandle 0xE0354888, 0 = no such object
THUMB_FN(0xe079b84c,  FC_GetObjectPath)                   // FileComp::Catalog.c "GetObjPath"; (handle, char *path), sync: catalog lock + _FC_GetObjectPath 0xE03574F6 (path from the handle's type: 1 CRW, 2 JPG, 4 THM, 5 movie, 7 CRM, 8 HEIF; 0 = "FileType Not Found"); 0 = done, else 0x8211xxxx; 86 callers

/** Debug messages **/
THUMB_FN(0xe080a2d4,  DryosDebugMsg)                      // r0=class r1=level r2=format; e.g. "InitializeIntercom (%#x)" at 0xE0100AE4

/** Eventprocs (call by name) **/
THUMB_FN(0xe07f5a76,  call)                               // ExecuteEventProcedure, registered at 0xE0112722

/** GUI timers **/
THUMB_FN(0xe0864ce8,  SetHPTimerAfterNow)                 // System::HPTimer.c; see "comAdapterDelayMicroSecond : SetHPTimerAfterNow" (0xE067A574)
THUMB_FN(0xe0864d6e,  SetHPTimerNextTick)                 // System::HPTimer.c; next function, same worker (e085870c) as SetHPTimerAfterNow
THUMB_FN(0xe07f752a,  SetTimerAfter)                      // SystemIF::Timer1m.c
THUMB_FN(0xe07f75e0,  CancelTimer)                        // SystemIF::Timer1m.c block; CancelRefreshTimer (0xE0B835D4)

/** Memory allocation **/
THUMB_FN(0xe08094b4,  _AllocateMemory)                    // NG AllocateMemory
THUMB_FN(0xe080966c,  _FreeMemory)                        // uses the same heap [0x5348]; wrapper -> 0xE07D556A
THUMB_FN(0xe080933e,  GetMemoryInformation)               // called from _AllocateMemory(); "[MEM] ERROR GetMemoryInformation"
THUMB_FN(0xe0809312,  GetSizeOfMaxRegion)                 // called from _AllocateMemory(); "[MEM] ERROR GetSizeOfMaxRegion"
// R5.221 evidence (2026-12-28): the real public entries are the thunks at
// 0xE07F7728 (alloc, 207 call sites) and 0xE07F772E (free, 429 call sites).
// 0xE07F76B4 is an internal aligned-alloc helper taking alignment in r0
// (must be a power of two, min 32) and size in r1.  Pointing the public
// stub there passed size as an alignment and triggered its assertion
// (ERR70) inside fio_malloc().  0xE07F76EE is the raw free helper that only
// reads [r0-4] and calls _FreeMemory; the public free thunk first clears
// the uncacheable alias via 0xE04E2014.
THUMB_FN(0xe07f7728,  _alloc_dma_memory)                  // thunk: r1=r0(size), r0=0x20 -> 0xE07F76FC aligned alloc + set uncacheable bit (SystemIF::Cache.c)
THUMB_FN(0xe07f772e,  _free_dma_memory)                   // thunk -> 0xE07F771C: clear uncacheable alias (0xE04E2014), then 0xE07F76EE frees raw pointer
THUMB_FN(0xe04a6f7c,  _malloc)                            // Just before conditional uart_printf("can't malloc(%d)") (0xE029B65E)
THUMB_FN(0xe04a6fb4,  _free)                              // After malloc() in ROM; same pool 0xFCF48

/** Memory info **/
THUMB_FN(0xe07e7d24,  res_memshow)                        // DIGIX X replacement of smemShowFix(); eventproc "res_memshow", arg is POINTER to bitmask (1/2/4)
THUMB_FN(0xe02f2f88,  memmap_info)                        // Exception vector, DRYOS system memory etc
THUMB_FN(0xe032e7dc,  malloc_info)                        // Malloc Information
THUMB_FN(0xe032e874,  sysmem_info)                        // System Memory Information
THUMB_FN(0xe027ddb8,  GetSysMemInfo)                      // fills the 10 words sysmem_info prints (start, end, total, allocated, peak, count, free, max free block, free blocks); heap 0xFCF24, the one task stacks come from (0xE0166BC0); -1 in an interrupt

/** Misc **/
THUMB_FN(0xe07f2b5c,  uart_printf)                        // in init task, prints "%s READY\n" (0xE010075C)
// R5.221 evidence (2026-12-28): 0xE0124138 is the %s-only formatter used by
// DryosDebugMsg (single caller 0xE080A36C).  Using it as vsnprintf left %d/%x
// literal in magic.cfg and ML menu values.  The general formatter is
// 0xE012477C: it takes (buf, size, fmt, va_list), handles %d/%x/%X/%o/%s/%c,
// and is called from the log path that formats "*Data Lost*" (0xE01252F2).
THUMB_FN(0xe012477c,  vsnprintf)

/** Tasks (2) **/
DATA_PTR(    0x413c,  task_dispatch_hook)                 // R5 2.2.1 task switch 0xE07EF772 / 0xE07EFE90 loads [0x413c] and calls it as hook(reason, prev_task, next_task)
THUMB_FN(0xe011f908,  task_trampoline)                    // task_create -> e03c432c -> prepare_task_trampoline (e011e920) passes task_trampoline+1 to e014258e
THUMB_FN(0xe04f9420,  _get_task_info_by_id)               // called just before " CORE : %d\n" in exception dump (0xE01AEAAE); fills task_attr V5

/** Interrupts, inter-core RPC (for CONFIG_RPC, not enabled yet) **/
THUMB_FN(0xe0167c2c,  send_software_interrupt)            // (sgi, cpu_mask): GICD_SGIR 0xC1001F00 = cpu_mask << 16 | sgi; DryOS sends SGI 0xA with it to the other core (0xE07C1166)
// The next two are RAM code: firmware_entry (0xE0100076) copies ROM 0xE2039F20-0xE203C46C
// to 0xDFFC7000-0xDFFC954C before cstart, so they exist before any ML code runs.
// See M50.110 for why _request_RPC must not be called directly (use request_RPC()).
THUMB_FN(0xdffc7d72, _request_RPC)                        // ROM copy at 0xE203AC92; (func, arg): stores the request and sends SGI 0xC to the other core, -1 on timeout. A NULL request (0xDFFC7D18) parks the other core
THUMB_FN(0xdffc7d92,  clear_RPC_request)                  // ROM copy at 0xE203ACB2; 0x20 after _request_RPC, as on M50; clears the request slot under the same spinlock, returns 0

/** MMU (for CONFIG_MMU / CONFIG_MMU_REMAP, not enabled yet) **/
THUMB_FN(0xe07f71ea,  change_mmu_tables)                  // (ttbr0, ttbr1, cpu_id): DACR, TTBR0, TTBR1, CONTEXTIDR, TTBCR = 7, local TLBIALL. Same code as the bootloader's MMU enable 0xE0004A26; no caller in main firmware
ARM32_FN(0xe080b070,  memcpy_dryos)                       // R5 2.2.1 ARM memcpy: 4657 BLX-immediate callers; 32-byte ldm/stm loop, just before Thumb bzero32 0xE080B0EC

/** Recursive locks **/
THUMB_FN(0xe0809ca8,  CreateRecursiveLock)                // SystemIF::KerMisc.c; called with "PCOMNET_WINE CBMan" (0xE0AC58D4)
THUMB_FN(0xe07f55dc,  AcquireRecursiveLock)               // SystemIF::KerRLock.c
THUMB_FN(0xe07f56a6,  ReleaseRecursiveLock)               // SystemIF::KerRLock.c

/** Semaphores **/
THUMB_FN(0xe0809e38,  create_named_semaphore)             // SystemIF::KerSem.c; init_task calls it with "PU0Wait", "PU1Wait", "CCInit" (0xE0100B4E)
THUMB_FN(0xe0809fae,  give_semaphore)                     // SystemIF::KerSem.c, lines 0x162/0x167
THUMB_FN(0xe0809f34,  take_semaphore)                     // SystemIF::KerSem.c, lines 0x133/0x136
THUMB_FN(0xe0809f04,  take_semaphore_now)                 // SystemIF::KerSem.c; take with zero timeout, just before take_semaphore

/** GUI **/
DATA_PTR(    0x5474,  gui_main_struct)                    // R5 2.2.1 gui_main_task loads literal 0xE04A7B44 = 0x5474; r-mod R5 2.2.1 GUI queue context is also 0x5474
DATA_PTR(   0x19870,  gui_task_list)                      // R5 2.2.1: literal 0xE0AB72F8 / 0xE0AB74CC; controller code uses lock +0, head +4, current +8, signature +0x10
THUMB_FN(0xe04a7744,  gui_main_task)                      // via task_create("GuiMainTask"...) in UiOpe_Initialize (0xE04DE4C4)
THUMB_FN(0xe04a787a,  gui_enqueue_message)                // via string "warning! QueueLength=" and "GUI::GUI.c" in one function
THUMB_FN(0xe05a65ac,  gui_massive_event_loop)             // various "GUICMD_"* strings; tail-called from GMT_FUNCTABLE[0]
THUMB_FN(0xe07c65cc,  SetGUIRequestMode)                  // by debug message "SetGUIRequestMode(0x%08x)". New style (RP+)
// gui_init_end and GUI_Control DNE. Implemented via function_overrides.

/** Dialog API **/
THUMB_FN(0xe07e89cc,  dialog_redraw)                      // WINSYS_CreateDialogBox (0xE078DEAC)+0x2C like R5; checks pDialog signature (Dialog.c line 0x2BA). Really WINSYS_DisplayDialog: on a dialog already shown it only logs "already Display!!!"; the dirty-rect flush is 0xE078C8C4
THUMB_FN(0xe07c3254,  dialog_set_property_str)            // call with "RF-TEST" as 3rd arg (0xE0446DC0)
THUMB_FN(0xe07c8328,  dialog_refresh)                     // repaints a shown dialog's dirty rect; Canon calls it after changing items, in task CtrlSrv (format dialog 0xE0BAD0DC, 0xE0BAD356). 7 = bad signature, 0 = ok

/** GUI timers (2) **/
THUMB_FN(0xe0b16dbe,  StartDateTimer)                     // by debug message "MenuMain.c StartDateTimer(%#x)"
THUMB_FN(0xe0b16e36,  CancelDateTimer)                    // by debug message "CancelDateTimer"

/** Queue **/
THUMB_FN(0xe07e6b0c,  msg_queue_create)                   // SystemIF::KerQueue.c; used in UiOpe_Initialize() with "GuiMainQueue" (0xE04DE4B0)
THUMB_FN(0xe07e6bd0,  msg_queue_receive)                  // SystemIF::KerQueue.c; used in gui_main_task() (0xE04DE416)
THUMB_FN(0xe07e6d2e,  msg_queue_post)                     // SystemIF::KerQueue.c; used in gui_enqueue_message() (0xE04DE562)
THUMB_FN(0xe07e6d64,  msg_queue_count)                    // SystemIF::KerQueue.c; before "warning! QueueLength (%d)" (0xE0A9E110)

/** Memory **/
THUMB_FN(0xe099d268,  AllocateMemoryResource)             // System::RscWrap.c, dispatch via [0x527C+0]; "[RD ERROR] AllocateMemoryResource failed" after call
THUMB_FN(0xe099d296,  AllocateContinuousMemoryResource)   // System::RscWrap.c, dispatch via [0x527C+4]; "AllocateContinuousMemoryResource failed" after call
THUMB_FN(0xe099d2c4,  FreeMemoryResource)                 // System::RscWrap.c, dispatch via [0x527C+8]
THUMB_FN(0xe07ea5c8,  GetFirstChunkFromSuite)             // In ConcatMemorySuite-like fn 0xE07BCDC4, first function called; PackMem.c
THUMB_FN(0xe07eae4a,  GetNextMemoryChunk)                 // In ConcatMemorySuite-like fn 0xE07BCDC4, called in loop with param2 as 1st arg
THUMB_FN(0xe07ea36a,  GetMemoryAddressOfMemoryChunk)      // uses chunk from GetNextMemoryChunk(); returns [chunk+0x18]
THUMB_FN(0xe07ea036,  CreateMemoryChunk)                  // just after GetMemoryAddressOfMemoryChunk() in 0xE07BCDC4; also called from CreateMemorySuite(); malloc(0x30)
THUMB_FN(0xe07ea544,  AddMemoryChunk)                     // just after CreateMemoryChunk() in 0xE07BCDC4; appends to tail
THUMB_FN(0xe07eaa08,  CreateMemorySuite)                  // One of few xrefs of CreateMemoryChunk(); "System::PackMem.c", calls malloc(0x18)
THUMB_FN(0xe07ea778,  DeleteMemorySuite)                  // DebugMsg "DeleteMemorySuite 0x%x"
// disabled using CONFIG_MEMORY_SRM_NOT_WORKING
// DIGIC X does not use RscMgr anymore, those are dummy functions that just assert!
//THUMB_FN(0xe080bb28,  SRM_AllocateMemoryResourceFor1stJob)// DUMMY on DIGIC X: asserts in Resource::RscMgrOldApiStub.c line 43 - keep disabled (CONFIG_MEMORY_SRM_NOT_WORKING)
//THUMB_FN(0xe080bb32,  SRM_FreeMemoryResourceFor1stJob)    // DUMMY on DIGIC X: asserts in Resource::RscMgrOldApiStub.c line 45 - keep disabled

/** Uncategorized **/
DATA_PTR(   0x20bac,  sd_device)                          // R5 2.2.1 SD_DeviceCreate 0xE01E70B2 stores the device at [0x20BAC + index*4]; 0xE0195D9C maps StorageID 1 to index 0 and others to 1
THUMB_FN(0xe0b14d80,  _LoadCalendarFromRTC)               // Used in GUI_SetStartMovieRecDate() (0xE08CD214)
THUMB_FN(0xe0bb8cde,  ErrForCamera_handler)               // via debug msg: "DlgErrForCamera.c TERMINATE_WINSYS"

/** Properties **/
THUMB_FN(0xe07f2574,  _prop_cleanup)                      // PropertyMgr.c cmd 5 (token, prop); prop_register_slave+0x5AA like R5/850D/M6II
THUMB_FN(0xe07f1fca,  prop_register_slave)                // PropertyMgr.c cmd 3, copies propID list (list,count,handler,priv,token_handler)
THUMB_FN(0xe07f2098,  _prop_request_change)               // PropertyMgr.c cmd 6 (prop,addr,len); called after "update inner version string. \"%s\"" (0xE01015DC)

/** Shutter button (CONFIG_SW12_VIA_CC, see consts.h) **/
// CameraConductor callbacks of the physical shutter switch, from andrewpoison's port (227138ec7).
// Switch table 0xE0FE5C84 rows {7, 0xE0296519} / {8, 0xE029652F}; registered for MPU keys 5 / 6
// (0xE033A9B8), which Canon calls from SIO3_ISR via 0xE033AA4A / 0xE033AA50 -> 0xE033AA0E -> 0xE06D30AE.
// (status): 1 = pressed, else released. Leaf: strb status to [[0x10AB8]+0xDF] / [+0xE0], then
// tail call to the event post 0xE0287C2E (SW1 0x20000400 on / 0x20000800 off, SW2 0x20001000 / 0x20002000):
// two short IRQ-off sections, SetEventFlag, no wait; returns 0, or 7 after an assert if CC's event flag is bad.
THUMB_FN(0xe029aef4,  CC_SW1_CBR)
THUMB_FN(0xe029af0a,  CC_SW2_CBR)

/** Front lamp (FEATURE_TALLY_LIGHT) **/
THUMB_FN(0xe0972e4a,  SpecificToPartner)                  // (class, sub, len, buf): message to the MPU, buf is copied; front_lamp_set in function_overrides.c

/** General FEATURE_VRAM_RGBA stubs **/
//THUMB_FN(0xe02636fe,  VMIX_TransferRectangleToVram)       // via debug message "VMIX_TransferRectangleToVram %d %d"; not needed - reference for winsys_sem/XimrExe/_pXCM
//THUMB_FN(0xe0236402,  RENDERER_InitializeScreen)          // R5 2.2.1: loads WINSYS base 0x19988 from literal 0xE0236800; reference for _rgb_vram_info
DATA_PTR(   0x199cc,  winsys_sem)                         // R5 2.2.1 VMIX_InitializeScreen loads base 0x199C8, creates "Winsys_Wait_v" and stores handle at +4; VMIX_TransferRectangleToVram takes [base+4]
DATA_PTR(   0x19998,  _rgb_vram_info)                     // R5 2.2.1 RENDERER_InitializeScreen stores the pointer at [WINSYS+0x10]; base 0x19988 (literal 0xE0236800) -> 0x19998
// R5.221 evidence (2026-12-28): 0xE02636FE is VMIX_TransferRectangleToVram
// itself.  It gates the whole transfer on WINSYS state ([0x199C8+0x18]); from
// ML's redraw task in a static menu it returned before rendering, so ML's
// menu frames only appeared after a touch (Canon's transfer) or shutdown.
// The real XimrExe is 0xE01AA5F0 (Graphic::XimrApiSub.c, strings
// "Graphic::XimrApiSub.c" / "MR_ERR_GEN_01"); VMIX calls it at 0xE0263928 and
// 0xE0263AD4 and ORs its return into the "XimrExe" error log.  VMIX obtains
// its argument from 0xE0179EC0, which for index 0 returns XCM_PTR+0x10.
THUMB_FN(0xe01aa5f0,  XimrExe)

/** Touch event listener API used by src/menu.c **/
// Sets a callback in the touch client object at [0x10D30]+0x18.  Callback is
// invoked with (X, Y, Touch, ID); the ROM's default callback logs exactly
// those values ("test (X:%d,Y:%d) Touch:%d, ID:%d").  R5.221 wrapper:
// logs "RegisterReceiveTouchEventCallback" then stores the pointer through
// 0xE03F33BE -> 0xE03F33BE calls 0xE01D10D4.
THUMB_FN(0xe01fa240,  RegisterReceiveTouchEventCallback)

/** Sound effects (CONFIG_BEEP_SE, src/beep.c), AudioDS::AudioBeep.c **/
THUMB_FN(0xe08b1970,  SE_BeepStart)                       // "SE_BeepStart" 0xE0FB8BEC; (tag, 0x40-byte request): copies it, posts event 1 to "ABeepObject"; called by SE_PlayStart 0xE085E4F6, SE_TestWavPlayStart 0xE085E902
THUMB_FN(0xe08b19e0,  SE_BeepStop)                        // "SE_BeepStop" 0xE0FB8BFC; 0 = tone generator, 1 = PCM channel; posts event 2
THUMB_FN(0xe08b1cac,  SE_PlayPWMWait)                     // "SE_PlayPWMWait" 0xE0FB8CBC; waits for PCM state [[0xE628]+0x48] == 3 (msleep 11), SE_BeepStop(1) after 16 polls (at once if arg 0)

/** Canon GUI repaint (CONFIG_CANON_GUI_REPAINT, src/bmp.c canon_gui_repaint) **/
THUMB_FN(0xe0a0d774,  CtrlSrv_SetTimerAfter)              // WindowSystem::CtrlSrv.c: (delay_ms, cbr, overrun_cbr, arg), cbr(x, arg) runs in task CtrlSrv; odd return = error, 0x17 = CtrlSrv not up; e.g. 0xE044C378
THUMB_FN(0xe07e8c6a,  WINSYS_LockRefresh)                 // winsys_state+0xC ++
THUMB_FN(0xe07e8c2e,  WINSYS_UnlockRefresh)               // (x,y,w,h): winsys_state+0xC --; at 0, 0xE07B8CB4 repaints the 6 root windows in the rect + VMIX transfer. UpdateLiveViewDialog 0xE05E04CC ends with (0,0,0x400,0x21C)
DATA_PTR(   0x199f4,  winsys_state)                       // R5 2.2.1 WINSYS_LockRefresh/UnlockRefresh loads literal 0xE07E8E70 = 0x199f4; +0xC refresh batch count

/** Display layers per output (CONFIG_DISP_LAYERS, FEATURE_HDMI_INFO_SCREEN in src/tweaks.c) **/
// (id, layer, 0, 0): id < 0x3E7 asks the layer off / gives it back on that output; post to DispVramCtrl
// ([0xEA60], ids at +0x20, Panel masks +0x34, Line +0x64), no wait; 0 ok, 3 bad args. Layers: 0x10 image,
// 0x0E Canon's GUI (ML's drawing too). Canon: HDMI clean = GUI off on Line (E052F23E); seen on camera 12-04
THUMB_FN(0xe07dfd46,  DISP_LayerOnPanel)
THUMB_FN(0xe07e0128,  DISP_LayerOffPanel)
THUMB_FN(0xe07dfdea,  DISP_LayerOnLine)
THUMB_FN(0xe07e01d4,  DISP_LayerOffLine)
THUMB_FN(0xe07dfd98,  DISP_LayerOnEvf)
THUMB_FN(0xe07e017e,  DISP_LayerOffEvf)

/**
 * Things needed for CONFIG_COMPOSITOR_XCM.
 *
 * Like R5: two RGBA layers of 2048x1080, LCD area 720x480 at (152,30)
 * (WINSYS_SetRGBAVramActualSizeAndOffset 0xE078C82C).
 * With CONFIG_COMPOSITOR_XCM we ask XCM via XCM_GetSourceSurface() for layer 0.
 */
THUMB_FN(0xe017a1fc,  XCM_GetSourceSurface)               // by debug message "XCM_GetSourceSurface layerIndex = %d"
THUMB_FN(0xe0179f7a,  XCM_SetSourceSurface)               // "XCM_SetSourceSurface layerIndex = %d"; (xcm, layer < 4, MARV): xcm+0x1700+layer*0x24, sets xcm+0x1798 (changed)
THUMB_FN(0xe017a234,  XCM_SetSourceArea)                  // "XCM_SetSourceArea layerIndex = %d"; (xcm, layer, x, y, w, h) as u16 at xcm+0x1704+layer*0x24
THUMB_FN(0xe091bf76,  MemifWindow_GetIBusAddress)         // CPU address -> 64-bit IBus address via the memif windows (0x1355A4); called by CreateMARV 0xE0535FA8
THUMB_FN(0xe0179d46,  XCM_MakeContext)                    // by debug message "XCM_MakeContext Illegal handle"; (xcm): rebuilds the Ximr contexts after XCM_Set*, under winsys_sem before XimrExe (VMIX_TransferRectangleToVram 0xE0260C16)
DATA_PTR(  0x150c50,  _pXCM)                              // R5 2.2.1 XCM code: literal 0xE0263CC8 = 0x150C5C, subs #12 -> 0x150C50; multiple contexts indexed from this base

/** Wrong on purpose **/
DATA_PTR(       0x0,  LCD_Palette)                        // DIGIC X has no palette

/** App handlers **/
THUMB_FN(0xe0766d20,  PlayMain_handler)                   // via debug string "PlayMain_StartPlayMain", handler passed to WINSYS_CreateDialogBox
THUMB_FN(0xe0aaba4a,  ShootOlcApp_handler)                // via debug string "StartShootOlcApp PushPalette(%d)"
THUMB_FN(0xe0601d2a,  LiveViewApp_handler)                // via debug string "StartLiveViewApp(%#x)"
//THUMB_FN(0xe0ba0a10,  LiveViewShutterApp_handler)         // via debug string "StartLiveViewShutterApp"
THUMB_FN(0xe0824c00,  PlayMovieGuideApp_handler)          // via debug string "PlayMovieGuide_Start" (DlgPlayMovieGuide.c), handler passed to WINSYS_CreateDialogBox

/** Dialog pointers of the apps above (result of WINSYS_CreateDialogBox) **/
//DATA_PTR(   0x16de4,  PlayMain_dialog)                    // via debug string "PlayMain_StartPlayMain", result of WINSYS_CreateDialogBox (0x16DD4+0x10)
//DATA_PTR(   0x21300,  ShootOlcApp_dialog)                 // via debug string "StartShootOlcApp PushPalette(%d)", result of WINSYS_CreateDialogBox
DATA_PTR(   0x16ad4,  LiveViewApp_dialog)                 // R5 2.2.1 StartLiveViewApp 0xE0601D2A loads globals base 0x16AD0 (literal 0xE06020FC) and stores the created dialog at +4
//DATA_PTR(   0x2081c,  LiveViewShutterApp_dialog)          // via debug string "StartLiveViewShutterApp", result of WINSYS_CreateDialogBox

/** UNUSED but referenced elsewhere **/
//THUMB_FN(0xe078deac,  WINSYS_CreateDialogBox)             // Equiv. of CreateDialogBox(); forces layer ID 0; called before "Start*App WINSYS_CreateDialogBox(%#x)" messages
//THUMB_FN(0xe078dec2,  WINSYS_CreateDialogBoxEx)           // CreateDialogBox with extra layer ID arg (6 args); wraps core 0xE078DC58 (8 args); used with layer 1 by StartLiveViewSilentShutterApp
//THUMB_FN(0xe089f256,  MemifWindow_GetIBusAddress)         // Peripheral::MemifWindow.c: CPU addr -> 64-bit IBus addr (r0:r1), asserts addr < 0xC0000000
//THUMB_FN(0xe09499d4,  dump_file)                          // Edet::FmidCtrlDebug.c: saves to "A:/%s" or "B:/%s" ("Card is not mounted"); calls FIO_RemoveFile/CreateFile/WriteFile/CloseFile/Flush

/** PTP **/
THUMB_FN(0xe027d294,  ptp_register_handler)               // "[PTPtoFAPI]AddPTPOperationFunction"; args (opcode, handler, flag) - 3rd arg is a flag, not priv; Canon registers 0x9052..0x905B with it at 0xE026B278
