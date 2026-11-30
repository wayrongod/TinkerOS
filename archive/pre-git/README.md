# Pre-git archive (TinkerOS 0.1.0 – 0.2.0)

This directory preserves what survived from the milestones before TinkerOS was
put under version control. It is a historical archive, **not** a source
release and not a reproducible build.

## Why there is no 0.1.0/0.2.0 source tree

The project lived in a single working directory that was not a git repository
until the 0.3.0 release. When files were rewritten for the next milestone, the
previous version of the tree was overwritten. No commits, stashes or backups of
the 0.1.0 and 0.2.0 sources exist.

The first commit in this repository is therefore 0.3.0. The files below are
recovered logs, screenshots and early UEFI experiments; they document that the
milestones happened, but they cannot rebuild those exact kernels.

## Timeline

| Milestone | What it was | Surviving evidence |
|---|---|---|
| 0.1.0 | First bootable kernel, loaded by Limine 12.11.3, serial console only, no scheduler | `0.1.0/limine-host.log`, `0.1.0/limine-qemu.log` |
| pre-0.2.0 | First self-written UEFI application: prints a hello line to ConOut and COM1, does not load a kernel yet | `uefi-hello/hello.c`, `uefi-hello/BOOTX64.EFI`, `uefi-hello/esp.img.xz` |
| 0.2.0 | Own UEFI loader replaces Limine: ELF loading, GOP framebuffer, higher-half kernel, `boot_info` handoff | `0.2.0/own-loader-boot.log`, `0.2.0/screenshot.png` |
| 0.3.0 | GDT/TSS, IDT, PIC, PIT, PS/2, physical allocator and interactive shell; first public git release | see the `v0.3.0` tag and GitHub release |

The 0.2.0 screenshot is a real 1280×800 QEMU/OVMF framebuffer capture showing
`TinkerOS 0.2.0`, the `TinkerOS UEFI 0.2.0` loader line and the 2 GiB memory
map.

## Contents

```
archive/pre-git/
├── 0.1.0/
│   ├── limine-host.log      boot on a 14 GiB host, Limine, 20 memory regions
│   └── limine-qemu.log      boot in QEMU with 2 GiB RAM, Limine, 33 regions
├── 0.2.0/
│   ├── own-loader-boot.log  own loader + kernel boot transcript
│   └── screenshot.png       1280×800 framebuffer screenshot of 0.2.0
├── uefi-hello/
│   ├── hello.c              source of the first own UEFI application
│   ├── BOOTX64.EFI          compiled hello application (~6 KiB)
│   └── esp.img.xz           GPT/FAT32 ESP image containing that BOOTX64.EFI
├── SHA256SUMS
└── README.md
```

`hello.c` is an early standalone experiment: it defines the minimal UEFI
tables by hand, writes to ConOut and COM1, and returns. It is unrelated to the
current loader and is kept only for provenance.

The ESP image is a 64 MiB GPT disk with one FAT32 partition. It has no kernel:
firmware boots `EFI/BOOT/BOOTX64.EFI`, the application prints
`TinkerOS: own UEFI loader says hello`, and control returns to the firmware.

```bash
xz -dk esp.img.xz
qemu-system-x86_64 -M q35 -m 512 \
  -drive if=pflash,unit=0,format=raw,file=/usr/share/OVMF/OVMF_CODE.fd,readonly=on \
  -drive if=pflash,unit=1,format=raw,file=/usr/share/OVMF/OVMF_VARS.fd \
  -drive file=esp.img,format=raw,if=ide -boot c
```

## Integrity

`SHA256SUMS` covers every file in this directory except itself:

```bash
cd archive/pre-git
sha256sum -c SHA256SUMS
```
