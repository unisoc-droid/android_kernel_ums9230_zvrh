# Build the exact-parity GPL-2.0 adaptive_ts.ko from the OSS kernel source
# tree against the ZVRH kernel. No vendor .ko or proprietary blob is used.

KSRC ?= /home/zovrah/Projects/ki5m/kernel-ums9230-5.4
KDIR ?= /tmp/opencode/zvrh-out
CLANG_BIN ?= /tmp/opencode/toolchain/clang-r416183b/bin
BC_BIN ?= /tmp/opencode/tools-bc/bin
CROSS_COMPILE ?= aarch64-linux-gnu-

GPL_SRC := $(KSRC)/kernel_modules/kernel5.4/input/touchscreen/adaptive_ts_transsion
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
	ln -sfn $(GPL_SRC)/*.c $@/
	for h in $(GPL_SRC)/*.h; do sed -f $(CURDIR)/compat.sed "$$h" > "$@/$$(basename $$h)"; done
	cp -f $(CURDIR)/Kbuild $@/Kbuild
	echo '/* clean-room: no vendor firmware blob embedded; runtime FW comes from /vendor/firmware */' > $@/nt36xxx_fw_sample.i

clean:
	rm -rf $(BUILD_DIR)
