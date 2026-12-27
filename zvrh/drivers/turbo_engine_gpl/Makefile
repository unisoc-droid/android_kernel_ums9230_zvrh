# SPDX-License-Identifier: Apache-2.0
# Build clean-room turbo_engine.ko against the ZVRH ThinLTO kernel output.
KSRC ?= /home/zovrah/Projects/ki5m/kernel-ums9230-5.4
KDIR ?= /tmp/opencode/zvrh-thin-out
CLANG_BIN ?= /tmp/opencode/toolchain/clang-r416183b/bin
BC_BIN ?= /tmp/opencode/tools-bc/bin
CROSS_COMPILE ?= aarch64-linux-gnu-

obj-m := turbo_engine.o
ccflags-y := -fno-stack-protector

export PATH := $(BC_BIN):$(CLANG_BIN):$(PATH)
export PKG_CONFIG_PATH ?= /usr/lib/openssl-3/pkgconfig
# kbuild reads Module.symvers from the external module directory.
export KBUILD_EXTRA_SYMBOLS := $(CURDIR)/tran_turbo.symvers

KBUILD_ARGS := -C $(KSRC) O=$(KDIR) ARCH=arm64 LLVM=1 LLVM_IAS=1 \
	CROSS_COMPILE=$(CROSS_COMPILE) LOCALVERSION= \
	KBUILD_EXTRA_SYMBOLS=$(CURDIR)/tran_turbo.symvers M=$(CURDIR)

.PHONY: all clean

all:
	$(MAKE) $(KBUILD_ARGS) modules

clean:
	$(MAKE) $(KBUILD_ARGS) clean
