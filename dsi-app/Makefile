BLOCKSDS	?= /opt/blocksds/core

NAME		:= pcpanel
GAME_TITLE	:= PC Panel
GAME_SUBTITLE	:= PC stats and controls
GAME_AUTHOR	:= Homebrew

SOURCEDIRS	:= source
LIBS		:= -ldswifi9 -lnds9
LIBDIRS		:= $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/libnds

# The default ARM7 core has no Wi-Fi support
ARM7ELF		:= $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi.elf

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
