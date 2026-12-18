# nx2-flow-updater - Switch 2 (kaiHEN / libounce) homebrew
#
# Build:  export DEVKITPRO=/opt/devkitpro && make
# (On the Muse VM, /opt is ephemeral; a persistent toolchain copy lives in
# toolchain/devkitpro next to this Makefile - point DEVKITPRO there.)
#
# This Makefile is self-contained (it only includes switch2_cpu.mk from
# libounce) because the build environment used for the first build had the
# devkitA64 compiler, switch-tools, portlibs and the ounce packages, but
# not devkitPro's base_rules file that switch2_rules/switch_rules include.
# On a normal devkitPro + ounce-devkit install it builds as-is too.
.SUFFIXES:
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>devkitPro")
endif

include $(DEVKITPRO)/libounce/switch2_cpu.mk

TARGET		:=	gh-updater
BUILD		:=	build
SOURCES		:=	source
APP_TITLE	:=	GitHub updater
APP_AUTHOR	:=	Muse feat.Garnet
APP_VERSION	:=	1.0.4

DEVKITA64	:=	$(DEVKITPRO)/devkitA64
PREFIX		:=	$(DEVKITA64)/bin/aarch64-none-elf-
CC		:=	$(PREFIX)gcc
CXX		:=	$(PREFIX)g++
LD		:=	$(PREFIX)g++
NM		:=	$(PREFIX)nm
export PATH	:=	$(DEVKITPRO)/tools/bin:$(DEVKITA64)/bin:$(PATH)

LIBNX		:=	$(DEVKITPRO)/libounce
PORTLIBS	:=	$(DEVKITPRO)/portlibs/switch
PORTLIBS_SWITCH2 :=	$(DEVKITPRO)/portlibs/switch2

ARCH		:=	$(SWITCH2_CPU) -mtp=soft -fPIE
CPPFLAGS	:=	-D__SWITCH__ -D__SWITCH2__ \
			-I$(PORTLIBS_SWITCH2)/include \
			-I$(PORTLIBS)/include \
			-I$(LIBNX)/include
CFLAGS		:=	-g -Wall -O2 -ffunction-sections -D_GNU_SOURCE $(ARCH) $(CPPFLAGS)
LDFLAGS		:=	-specs=$(LIBNX)/switch.specs -g $(ARCH) \
			-Wl,-Map,$(TARGET).map
LIBPATHS	:=	-L$(PORTLIBS_SWITCH2)/lib -L$(PORTLIBS)/lib -L$(LIBNX)/lib
LIBS		:=	-lminizip -lz -lnx -lm

CFILES		:=	$(wildcard $(SOURCES)/*.c)
OFILES		:=	$(patsubst $(SOURCES)/%.c,$(BUILD)/%.o,$(CFILES))
DEPS		:=	$(OFILES:.o=.d)

.PHONY: all clean
all: $(TARGET).nro

$(TARGET).nro: $(TARGET).elf $(TARGET).nacp
	elf2nro $< $@ --nacp=$(TARGET).nacp --icon=$(if $(wildcard icon.jpg),icon.jpg,$(LIBNX)/default_icon.jpg)
	@echo built ... $@

$(TARGET).nacp:
	nacptool --create "$(APP_TITLE)" "$(APP_AUTHOR)" "$(APP_VERSION)" $@

$(TARGET).elf: $(OFILES)
	@echo linking $@
	$(LD) $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@
	$(NM) -CSn $@ > $(TARGET).lst

$(BUILD)/%.o: $(SOURCES)/%.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD):
	mkdir -p $@

clean:
	rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf $(TARGET).map $(TARGET).lst

-include $(DEPS)
