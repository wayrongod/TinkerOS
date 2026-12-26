# TinkerOS build system
#
# The boot path is completely self-contained:
#   UEFI firmware -> EFI/BOOT/BOOTX64.EFI (our loader) -> kernel ELF
#
# Targets:
#   make             - build the bootable GPT/ESP disk image
#   make kernel      - build only the kernel ELF
#   make loader      - build only BOOTX64.EFI
#   make image       - build build/tinkeros.img
#   make dist        - build versioned release artifacts in build/dist
#   make backup      - dist plus source tarball, git bundle and checksums
#   make run         - boot the image in QEMU with OVMF and a window
#   make run-headless - boot with serial output only

.SUFFIXES:
.DELETE_ON_ERROR:

NAME        := tinkeros
VERSION     := $(shell cat VERSION)
BUILD_DIR   := build
OBJ_DIR     := $(BUILD_DIR)/obj
LOADER_OBJ_DIR := $(BUILD_DIR)/loader-obj
KERNEL      := $(BUILD_DIR)/$(NAME).elf
LOADER      := $(BUILD_DIR)/BOOTX64.EFI
IMAGE       := $(BUILD_DIR)/$(NAME).img
ESP_SIZE    := 128M

DIST_DIR    := $(BUILD_DIR)/dist
DIST_STEM   := $(NAME)-$(VERSION)-x86_64
DIST_IMAGE  := $(DIST_DIR)/$(DIST_STEM).img.xz
DIST_KERNEL := $(DIST_DIR)/$(DIST_STEM).elf
DIST_LOADER := $(DIST_DIR)/$(DIST_STEM)-BOOTX64.EFI

USER_LIBC   := $(BUILD_DIR)/user/libc.o
USER_CRT0   := $(BUILD_DIR)/user/crt0.o
USER_HELLO  := $(BUILD_DIR)/user-hello.elf
USER_SH     := $(BUILD_DIR)/user-sh.elf
USER_CORE   := $(BUILD_DIR)/user-coreutils.elf
USER_FORK   := $(BUILD_DIR)/user-forktest.elf
USER_PIPE   := $(BUILD_DIR)/user-pipetest.elf
USER_SIG    := $(BUILD_DIR)/user-sigtest.elf
USER_COW    := $(BUILD_DIR)/user-cowtest.elf
USER_POLL   := $(BUILD_DIR)/user-polltest.elf

USER_CFLAGS := \
    -ffile-prefix-map=$(CURDIR)=. \
    -std=gnu11 -O2 -g \
    -Wall -Wextra \
    -ffreestanding -fno-builtin -fno-stack-protector \
    -fno-pic -fno-pie -fcf-protection=none \
    -m64 -march=x86-64 \
    -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mno-80387 \
    -I include -I user

USER_LDFLAGS := \
    -nostdlib -nostartfiles -static -no-pie \
    -Wl,--entry=_start \
    -Wl,-z,noexecstack

CC          := gcc
LD          := ld

OVMF_DIR     := vendor/ovmf
OVMF_TARBALL := vendor/edk2-ovmf-bins.tar.gz
OVMF_URL     := https://github.com/osdev0/edk2-ovmf-stable-bins/releases/latest/download/edk2-ovmf-bins.tar.gz

KERNEL_CFLAGS := \
    -ffile-prefix-map=$(CURDIR)=. \
    -std=gnu11 -O2 -g \
    -Wall -Wextra \
    -ffreestanding -fno-builtin -fno-common -fno-strict-aliasing \
    -fstack-protector-strong -mstack-protector-guard=global -fno-stack-clash-protection \
    -fno-asynchronous-unwind-tables -fno-unwind-tables \
    -fno-pic -fno-pie -fcf-protection=none \
    -m64 -march=x86-64 -mcmodel=kernel \
    -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mno-80387 \
    -DTINKEROS_VERSION=\"$(VERSION)\" \
    -I include -I kernel/src

LOADER_CFLAGS := \
    -ffile-prefix-map=$(CURDIR)=. \
    -std=gnu11 -O2 -g \
    -Wall -Wextra \
    -ffreestanding -fno-builtin -fno-common -fno-strict-aliasing \
    -fno-stack-protector -fno-stack-clash-protection \
    -fno-asynchronous-unwind-tables -fno-unwind-tables \
    -fno-pic -fno-pie -fcf-protection=none -fno-ident \
    -fshort-wchar \
    -m64 -march=x86-64 \
    -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mno-80387 \
    -DLOADER_VERSION=\"$(VERSION)\" \
    -I include -I loader

CPPFLAGS := -MMD -MP

KERNEL_LDFLAGS := \
    -nostdlib -static -no-pie \
    -Wl,-z,max-page-size=0x1000 \
    -Wl,-z,noexecstack \
    -Wl,--gc-sections \
    -Wl,-m,elf_x86_64 \
    -Wl,-T,kernel/linker.ld

LOADER_LDFLAGS := \
    --no-insert-timestamp \
    -nostdlib -m i386pep \
    --subsystem 10 \
    --enable-reloc-section \
    --dynamicbase \
    --nxcompat \
    --image-base 0x10000000 \
    --file-alignment 0x200 \
    --section-alignment 0x1000 \
    --no-insert-timestamp \
    -e efi_main

KERNEL_C_SOURCES := $(wildcard kernel/src/*.c)
KERNEL_S_SOURCES := $(wildcard kernel/src/*.S)
KERNEL_OBJECTS := \
    $(patsubst kernel/src/%.c,$(OBJ_DIR)/%.c.o,$(KERNEL_C_SOURCES)) \
    $(patsubst kernel/src/%.S,$(OBJ_DIR)/%.S.o,$(KERNEL_S_SOURCES))
KERNEL_DEPS := $(KERNEL_OBJECTS:.o=.d)

LOADER_C_SOURCES := $(wildcard loader/*.c)
LOADER_S_SOURCES := $(wildcard loader/*.S)
LOADER_OBJECTS := \
    $(patsubst loader/%.c,$(LOADER_OBJ_DIR)/%.c.o,$(LOADER_C_SOURCES)) \
    $(patsubst loader/%.S,$(LOADER_OBJ_DIR)/%.S.o,$(LOADER_S_SOURCES))
LOADER_DEPS := $(LOADER_OBJECTS:.o=.d)

.PHONY: all kernel loader image dist backup ovmf run run-headless run-uefi run-uefi-headless clean distclean help

all: image

kernel: $(KERNEL)

loader: $(LOADER)

image: $(IMAGE)

ovmf: $(OVMF_DIR)/.extracted

$(KERNEL): $(KERNEL_OBJECTS) kernel/linker.ld
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_LDFLAGS) $(KERNEL_OBJECTS) -o $@
	@echo "  KERNEL  $@"

$(OBJ_DIR)/%.c.o: kernel/src/%.c VERSION
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) $(CPPFLAGS) -c $< -o $@

$(OBJ_DIR)/%.S.o: kernel/src/%.S
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) $(CPPFLAGS) -c $< -o $@

$(LOADER): $(LOADER_OBJECTS)
	@mkdir -p $(dir $@)
	$(LD) $(LOADER_LDFLAGS) $(LOADER_OBJECTS) -o $@
	@echo "  LOADER  $@"

$(LOADER_OBJ_DIR)/%.c.o: loader/%.c VERSION
	@mkdir -p $(dir $@)
	$(CC) $(LOADER_CFLAGS) $(CPPFLAGS) -c $< -o $@

$(LOADER_OBJ_DIR)/%.S.o: loader/%.S
	@mkdir -p $(dir $@)
	$(CC) $(LOADER_CFLAGS) $(CPPFLAGS) -c $< -o $@

$(USER_LIBC): user/libc.c user/libc.h include/tinkeros/syscall.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_CRT0): user/crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_HELLO): user/hello.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/hello.c $(USER_LIBC) $(USER_CRT0)

$(USER_SH): user/sh.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/sh.c $(USER_LIBC) $(USER_CRT0)

$(USER_CORE): user/coreutils.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/coreutils.c $(USER_LIBC) $(USER_CRT0)

$(USER_FORK): user/forktest.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/forktest.c $(USER_LIBC) $(USER_CRT0)

$(USER_PIPE): user/pipetest.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/pipetest.c $(USER_LIBC) $(USER_CRT0)

$(USER_SIG): user/sigtest.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/sigtest.c $(USER_LIBC) $(USER_CRT0)

$(USER_COW): user/cowtest.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/cowtest.c $(USER_LIBC) $(USER_CRT0)

$(USER_POLL): user/polltest.c user/libc.h $(USER_LIBC) $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(USER_LDFLAGS) -o $@ user/polltest.c $(USER_LIBC) $(USER_CRT0)

$(IMAGE): Makefile $(LOADER) $(KERNEL) $(USER_HELLO) $(USER_SH) $(USER_CORE) $(USER_FORK) $(USER_PIPE) $(USER_SIG) $(USER_COW) $(USER_POLL)
	@command -v parted >/dev/null 2>&1 || { \
		echo "error: parted not found. Install it with:"; \
		echo "  sudo apt install parted mtools"; \
		exit 1; }
	@command -v mformat >/dev/null 2>&1 || { \
		echo "error: mtools not found. Install it with:"; \
		echo "  sudo apt install parted mtools"; \
		exit 1; }
	rm -f $@
	truncate -s $(ESP_SIZE) $@
	parted -s $@ mklabel gpt \
		mkpart ESP fat32 1MiB 100% \
		set 1 esp on
	mformat -i $(IMAGE)@@1M -T $$(( $$(stat -c %s $(IMAGE)) / 512 - 2048 - 33 )) -F -v TINKEROS ::
	mmd -i $(IMAGE)@@1M ::/EFI ::/EFI/BOOT ::/EFI/TINKEROS
	mcopy -i $(IMAGE)@@1M $(LOADER) ::/EFI/BOOT/BOOTX64.EFI
	mcopy -i $(IMAGE)@@1M $(KERNEL) ::/EFI/TINKEROS/KERNEL.ELF
	mmd -i $(IMAGE)@@1M ::/BIN ::/REPO ::/REPO/hello ::/var ::/var/tink
	mcopy -i $(IMAGE)@@1M $(USER_HELLO) ::/BIN/hello
	mcopy -i $(IMAGE)@@1M $(USER_SH) ::/BIN/sh
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/core
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/ls
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/cat
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/cp
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/mv
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/rm
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/mkdir
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/touch
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/write
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/append
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/echo
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/ps
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/pid
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/ppid
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/kill
	mcopy -i $(IMAGE)@@1M $(USER_CORE) ::/BIN/clear
	mcopy -i $(IMAGE)@@1M $(USER_FORK) ::/BIN/forktest
	mcopy -i $(IMAGE)@@1M $(USER_PIPE) ::/BIN/pipetest
	mcopy -i $(IMAGE)@@1M $(USER_SIG) ::/BIN/sigtest
	mcopy -i $(IMAGE)@@1M $(USER_COW) ::/BIN/cowtest
	mcopy -i $(IMAGE)@@1M $(USER_POLL) ::/BIN/polltest
	printf 'name: hello\nversion: 1.0.0\ndescription: demo package for tink\n' > $(BUILD_DIR)/pkg-meta.txt
	printf 'Hello from tink package\n' > $(BUILD_DIR)/pkg-hello.txt
	mcopy -i $(IMAGE)@@1M $(BUILD_DIR)/pkg-meta.txt ::/REPO/hello/META
	mcopy -i $(IMAGE)@@1M $(BUILD_DIR)/pkg-hello.txt ::/REPO/hello/hello.txt
	: > $(BUILD_DIR)/empty.tfs
	mcopy -i $(IMAGE)@@1M $(BUILD_DIR)/empty.tfs ::/TINKFS.TFS
	@echo "  IMAGE   $@"

dist: $(IMAGE)
	@command -v xz >/dev/null 2>&1 || { \
		echo "error: xz not found. Install it with:"; \
		echo "  sudo apt install xz-utils"; \
		exit 1; }
	rm -rf $(DIST_DIR)
	mkdir -p $(DIST_DIR)
	xz -T0 -6 -c $(IMAGE) > $(DIST_IMAGE)
	cp $(KERNEL) $(DIST_KERNEL)
	cp $(LOADER) $(DIST_LOADER)
	cd $(DIST_DIR) && sha256sum \
		$(notdir $(DIST_IMAGE)) \
		$(notdir $(DIST_KERNEL)) \
		$(notdir $(DIST_LOADER)) > SHA256SUMS
	@echo "  DIST    $(DIST_DIR)"
	@ls -lh $(DIST_DIR)

backup: dist
	@command -v git >/dev/null 2>&1 || { \
		echo "error: git not found, cannot create the source bundle"; \
		exit 1; }
	scripts/package-release.sh HEAD

$(OVMF_TARBALL):
	@mkdir -p vendor
	curl -fL --retry 3 -o $@ $(OVMF_URL)

$(OVMF_DIR)/.extracted: $(OVMF_TARBALL)
	rm -rf $(OVMF_DIR)
	mkdir -p $(OVMF_DIR)
	tar -xzf $< -C $(OVMF_DIR) --strip-components=1 \
		edk2-ovmf-bins/ovmf-code-x86_64.fd \
		edk2-ovmf-bins/ovmf-vars-x86_64.fd
	touch $@

run: $(IMAGE)
	@command -v qemu-system-x86_64 >/dev/null 2>&1 || { \
		echo "error: qemu-system-x86_64 not found. Install it with:"; \
		echo "  sudo apt install qemu-system-x86 qemu-system-gui"; \
		exit 1; }
	cp "$(OVMF_VARS)" $(BUILD_DIR)/OVMF_VARS.fd
	qemu-system-x86_64 -M pc -m 2G \
		-drive if=pflash,unit=0,format=raw,file=$(OVMF_CODE),readonly=on \
		-drive if=pflash,unit=1,format=raw,file=$(BUILD_DIR)/OVMF_VARS.fd \
		-drive file=$(IMAGE),format=raw,if=ide \
		-boot c -serial stdio -display gtk

run-headless: $(IMAGE)
	@command -v qemu-system-x86_64 >/dev/null 2>&1 || { \
		echo "error: qemu-system-x86_64 not found. Install it with:"; \
		echo "  sudo apt install qemu-system-x86"; \
		exit 1; }
	cp "$(OVMF_VARS)" $(BUILD_DIR)/OVMF_VARS.fd
	qemu-system-x86_64 -M pc -m 2G \
		-drive if=pflash,unit=0,format=raw,file=$(OVMF_CODE),readonly=on \
		-drive if=pflash,unit=1,format=raw,file=$(BUILD_DIR)/OVMF_VARS.fd \
		-drive file=$(IMAGE),format=raw,if=ide \
		-boot c -serial stdio -display none

run-uefi: run

run-uefi-headless: run-headless

clean:
	rm -rf $(BUILD_DIR)

distclean: clean
	rm -rf vendor

help:
	@echo "TinkerOS $(VERSION)"
	@echo ""
	@echo "  make             build the bootable GPT/ESP image"
	@echo "  make kernel      build kernel ELF only"
	@echo "  make loader      build BOOTX64.EFI only"
	@echo "  make image       build build/tinkeros.img"
	@echo "  make dist        build versioned release artifacts in build/dist"
	@echo "  make backup      dist + source tarball + git bundle + checksums"
	@echo "  make run         boot the image in QEMU (UEFI/OVMF, window)"
	@echo "  make run-headless boot the image in QEMU (UEFI/OVMF, serial only)"
	@echo "  make test        calendar, TinkFS and two QEMU boots on a disposable disk"
	@echo "  make test-host   calendar and TinkFS tests without QEMU"
	@echo "  make clean       remove build artifacts"
	@echo "  make distclean   also remove downloaded OVMF"

-include $(KERNEL_DEPS) $(LOADER_DEPS)

# A system OVMF pair can be used without downloading firmware.
OVMF_CODE ?= $(OVMF_DIR)/ovmf-code-x86_64.fd
OVMF_VARS ?= $(OVMF_DIR)/ovmf-vars-x86_64.fd
TEST_RAM ?= 512M

.PHONY: smoke
ifeq ($(OVMF_CODE),$(OVMF_DIR)/ovmf-code-x86_64.fd)
smoke run run-headless: $(OVMF_DIR)/.extracted
endif
smoke: $(IMAGE)
	python3 scripts/smoke.py "$(IMAGE)" "$(OVMF_CODE)" "$(OVMF_VARS)" "$(VERSION)" --ram "$(TEST_RAM)"

.PHONY: test test-host
test: test-host smoke

test-host:
	@mkdir -p $(BUILD_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror -Iinclude -iquote kernel/src tests/calendar.c kernel/src/calendar.c -o $(BUILD_DIR)/test-calendar
	$(BUILD_DIR)/test-calendar
	$(CC) -std=c11 -Wall -Wextra -Werror -Iinclude -iquote kernel/src tests/storage.c kernel/src/tinkfs.c -o $(BUILD_DIR)/test-storage
	$(BUILD_DIR)/test-storage
