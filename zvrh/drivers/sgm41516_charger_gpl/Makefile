# Build a GPL-2.0 sgm41516_charger.ko from the in-tree GPL-2.0 sgm41512_chg.c
# using a clean-room ABI transform. No vendor .ko or proprietary blob is used.
# Stock extcon/PD additions (11 sgm41516_* symbols) are documented as an
# unimplemented gap in zvrh-docs/REA_ZWORD_SOURCE_MAP.md; this module is a host-build
# candidate only, not claimed device-verified.

KSRC ?= /home/zovrah/Projects/ki5m/kernel-ums9230-5.4
KDIR ?= /tmp/opencode/zvrh-thin-out
CLANG_BIN ?= /tmp/opencode/toolchain/clang-r416183b/bin
BC_BIN ?= /tmp/opencode/tools-bc/bin
CROSS_COMPILE ?= aarch64-linux-gnu-

GPL_SRC := $(KSRC)/drivers/power/supply/sgm41512_chg.c
BUILD_DIR := $(CURDIR)/.build

export PATH := $(BC_BIN):$(CLANG_BIN):$(PATH)
export PKG_CONFIG_PATH ?= /usr/lib/openssl-3/pkgconfig

KBUILD_ARGS := -C $(KSRC) O=$(KDIR) ARCH=arm64 LLVM=1 LLVM_IAS=1 \
	CROSS_COMPILE=$(CROSS_COMPILE) LOCALVERSION= M=$(BUILD_DIR)

.PHONY: all clean

all:
	$(MAKE) $(BUILD_DIR)
	$(MAKE) $(KBUILD_ARGS) modules

$(BUILD_DIR):
	mkdir -p $@
	sed -f $(CURDIR)/compat.sed $(GPL_SRC) > $@/sgm41516_charger_src.c
	cp -f $(CURDIR)/Kbuild $@/Makefile

clean:
	rm -rf $(BUILD_DIR)
