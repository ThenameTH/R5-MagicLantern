MODEL = R5
FW_VERSION = 221

TOP_DIR = ../..

AUTOEXEC_BASE = 0x800000
FIR_BASE = 0x800120

FIRMWARE_ID = 0x80000421 # placeholder from R5 1.5.2: 2.2.1 value not confirmed
MAIN_FIRMWARE_ADDR = 0xE0100000

# user_mem_start from cstart struct. Align to 0x10 up
RESTARTSTART = 0x1994B0 # R5 2.2.1: r-mod FW_USER_START 0x1994A8, align up to 16

# Cortex A9, binaries loaded as Thumb
CFLAGS_PLATFORM = -mthumb -mlong-calls
PLATFORM_ARCH = armv7-a

ML_BOOT_OBJ = boot-d678.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/function_overrides.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/faceyuv.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/compositor-r5.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/ui_draw.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/lut_shelf.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/shutter_sound.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/r5diag.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/r5_preshoot.o

# short in-camera help for this camera
ML_HELP_DIR = $(TOP_DIR)/platform/R5.221/doc

include ../Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/cam_complete
