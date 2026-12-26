# TinkerOS

[wayrongod](https://github.com/wayrongod) · x86_64 · UEFI

[![Release](https://img.shields.io/github/v/release/wayrongod/TinkerOS?sort=semver)](https://github.com/wayrongod/TinkerOS/releases)
[![License](https://img.shields.io/github/license/wayrongod/TinkerOS)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-x86__64%20UEFI-informational)](#)
[![Release build](https://github.com/wayrongod/TinkerOS/actions/workflows/release.yml/badge.svg)](https://github.com/wayrongod/TinkerOS/actions/workflows/release.yml)

**TinkerOS** is a small Unix-like operating system for x86_64 written from
scratch: its own UEFI loader, kernel, shell, filesystem and preemptive
process scheduler. No Limine, no GRUB and no `gnu-efi` in the image.

**TinkerOS** — небольшая Unix-подобная ОС для x86_64, которую я пишу с
нуля: свой UEFI-загрузчик, своё ядро, свой shell. Загрузчик и ядро собраны
на C и GNU as, без стандартной библиотеки и без чужих boot-компонентов.

```
TinkerOS 0.23.0
  ==================================================
  a small x86_64 operating system
  GDT, IDT, PIC, PIT, ATA, FAT32, ELF64, processes, user space
```

![TinkerOS boot](docs/screenshot.png)

_Скриншот из QEMU: framebuffer-консоль ядра после загрузки своим
UEFI-загрузчиком. Виден Tinker-логотип, карта памяти и интерактивный shell._

## Локальная сборка 0.23.0

В этой версии я добавил часы, диагностику и проверку записи на диск через две загрузки QEMU. Для первого запуска рекомендую виртуальную машину с классической платой PC и IDE. У загрузчика и ядра изменился формат boot_info, поэтому используй их из одной сборки.

В консоли ядра попробуй

```text
diag
date
write /tinkfs/note hello
tfs append note -Tinker
tfs sync
cat /tinkfs/note
```

После повторной загрузки с того же диска команда `cat /tinkfs/note` должна вывести `hello-Tinker`. На диске том хранится в файле `/TINKFS.TFS` внутри FAT32. Перед перезагрузкой или повторным монтированием выполни `tfs sync` и дождись `tinkfs: synced`. Пересборка образа заменяет его содержимое. Для своих данных используй отдельную копию.

Команда `date` показывает время прошивки с поправкой на тики PIT. Часовой пояс берётся как есть, сетевой синхронизации нет.

## Скачать / Download

Готовые образы лежат в [GitHub Releases](https://github.com/wayrongod/TinkerOS/releases).
У каждого релиза свой тег `vX.Y.Z`, исходники и образы прошлых версий
остаются доступными навсегда.

| Файл | Что это |
|---|---|
| `tinkeros-X.Y.Z-x86_64.img.xz` | загрузочный GPT-образ с FAT32 ESP (UEFI) |
| `tinkeros-X.Y.Z-x86_64.elf` | ELF-ядро для отладки и инспекции |
| `tinkeros-X.Y.Z-x86_64-BOOTX64.EFI` | отдельный UEFI-загрузчик |
| `tinkeros-X.Y.Z-source.tar.gz` | полный исходный код на момент релиза |
| `tinkeros-X.Y.Z.bundle` | git bundle со всей историей и тегами |
| `BUILD-INFO.txt` | коммит, дата сборки и версии компилятора/линкера |
| `SHA256SUMS` | контрольные суммы всех файлов |

```bash
version=0.3.0
base=https://github.com/wayrongod/TinkerOS/releases/download/v$version

curl -LO "$base/tinkeros-$version-x86_64.img.xz"
curl -LO "$base/SHA256SUMS"
sha256sum -c SHA256SUMS --ignore-missing
xz -dk "tinkeros-$version-x86_64.img.xz"
```

Запуск в QEMU (нужен пакет `ovmf`):

```bash
sudo apt install qemu-system-x86 ovmf
cp /usr/share/OVMF/OVMF_VARS_4M.fd ./TinkerVars.fd
qemu-system-x86_64 -M pc -m 2G -nic none \
  -drive if=pflash,unit=0,format=raw,file=/usr/share/OVMF/OVMF_CODE_4M.fd,readonly=on \
  -drive if=pflash,unit=1,format=raw,file=./TinkerVars.fd \
  -drive file=tinkeros-0.23.0-x86_64.img,format=raw,if=ide \
  -boot c
```

## Бэкап и восстановление

Каждый релиз — это не только образ, но и полный снимок проекта:

- `tinkeros-X.Y.Z-source.tar.gz` — исходники на теге без git-истории;
- `tinkeros-X.Y.Z.bundle` — git bundle со всеми ветками и тегами;
- `BUILD-INFO.txt` — точный коммит, дата и toolchain;
- `SHA256SUMS` — контрольные суммы всех вложений.

Любую версию можно восстановить без доступа к GitHub:

```bash
git clone tinkeros-0.3.0.bundle tinkeros-restored
cd tinkeros-restored
git tag -l
git checkout v0.3.0
```

GitHub дополнительно хранит теги и автоматические `Source code (zip/tar.gz)`
для каждого релиза. Локально полный backup-комплект собирается командой:

```bash
make backup     # build/dist: образ, ядро, загрузчик, source, bundle, sums
```

Исходники версий до 0.3.0 не сохранились: проект тогда ещё не был под git.
Уцелевшие логи, скриншот 0.2.0 и первый UEFI-hello лежат в
[`archive/pre-git/`](archive/pre-git/) и в отдельном prerelease
[`pre-git-archive`](https://github.com/wayrongod/TinkerOS/releases/tag/pre-git-archive).
Это исторические артефакты, а не воспроизводимая сборка.

## Что уже работает (0.23.0)

- [x] Свой UEFI-загрузчик `BOOTX64.EFI` на C + GNU as
- [x] Свой `struct boot_info` — единственный контракт между загрузчиком и ядром
- [x] Чтение ELF64-ядра с FAT32 ESP через UEFI Simple File System
- [x] Загрузка `PT_LOAD`-сегментов в физическую память, zero-fill `.bss`
- [x] Свои page tables: identity map, HHDM и higher-half ядро
- [x] `ExitBootServices`, переключение CR3, передача `boot_info` в `kmain`
- [x] Своя framebuffer-консоль (шрифт 8x8, масштаб 2x, скроллинг)
- [x] Serial-консоль COM1, 115200 8N1, вывод и ввод
- [x] `kprintf` с `%s %c %d %u %x %p` и `%l`/`%z`
- [x] Карта памяти UEFI, HHDM, RSDP, CPUID
- [x] Своя GDT, TSS и отдельный kernel stack
- [x] IDT на 256 векторов, обработчики исключений с дампом регистров и `CR2`
- [x] PIC remap, PIT на 100 Гц, счётчик тиков и uptime
- [x] PS/2 клавиатура (scancode set 1), ввод с клавиатуры и serial
- [x] Физический аллокатор страниц 4 КиБ (bitmap, первые 4 ГиБ)
- [x] Виртуальная память: `vmm_map_page`, `vmm_unmap_page`, `vmm_map_range`
      поверх page tables загрузчика, через HHDM, с `invlpg` и NX
- [x] Куча ядра: 64 МиБ по адресу `0xffffffff80400000`, `kmalloc`/`kfree`
      с first-fit free list и объединением блоков
- [x] Guard pages вокруг кучи и `-fstack-protector-strong` с `__stack_chk_fail`
- [x] Драйвер диска: ATA PIO (чтение/запись секторов), `disks`, `readsect`
- [x] GPT-парсер: поиск ESP-раздела по type GUID
- [x] Файловая система: FAT32 read/write на ESP, VFS, `ls`, `cat`, `mkdir`,
      `touch`, `write`, `append`, `rm`, `cp`
- [x] Ring 3: user-сегменты в GDT, TSS (RSP0), SYSCALL/SYSRET,
      `SYS_WRITE`, `SYS_READ`, `SYS_EXIT`, файловые и process-syscall'ы
- [x] Пакетный менеджер `tink`: `list`, `info`, `install`, `remove`,
      `installed`; репозиторий `/REPO` на ESP, манифесты в `/var/tink`
- [x] ELF64-загрузчик: `run PATH [ARGS]` загружает исполняемый файл
      с диска (PT_LOAD, BSS, entry point) в отдельном адресном пространстве
- [x] `argc`/`argv`: ядро строит начальный user stack, `crt0.S` вызывает
      `main(argc, argv)`, аргументы передаются в `spawn`, `exec` и `run`
- [x] `fork`: COW — shared read-only `PTE_COW`-страницы с per-page refcount,
      копия по первой записи; child получает собственный kernel stack и
      возвращается из `fork` со значением 0
- [x] `exec`: замена образа процесса с новым address space, user stack,
      kernel stack и переключением CR3 без потери процесса
- [x] `waitpid`: код возврата, zombie-процессы, `TINKER_WAIT_NOHANG`,
      parent/child связи и `getppid`
- [x] Анонимные pipes: `SYS_PIPE`, буферизованная передача, блокирующие
      read/write, EOF по закрытию write-конца, счётчики ссылок и `SYS_DUP2`
- [x] Unix-сигналы: `SYS_KILL`, `SYS_SIGNAL`, `SYS_SIGRETURN`, `SYS_PAUSE`,
      handler table, `SIGKILL`/`SIGTERM`/`SIGINT`/`SIGHUP`/`SIGQUIT`,
      `SIGCHLD`, `SIG_IGN`, безопасная доставка user-handler через `sigframe`
      и kernel-trampoline; `kill PID [SIG]`; `/BIN/SIGTEST`
- [x] Shell pipelines и redirection: `cmd1 | cmd2`, `cmd > file`, `cmd >> file`,
      `cmd < file`, несколько стадий, `fork` + `exec` на каждой
- [x] Вытесняющий планировщик: round-robin на PIT 100 Гц и `int $0xff`,
      `PROCESS_READY/RUNNING/WAITING/EXITED`, свой kernel stack и CR3 на процесс
- [x] `runbg PATH`, `wait PID` и `ps` для фоновых ELF-процессов
- [x] User space: libc, `/BIN/SH`, `/BIN/HELLO`, `/BIN/FORKTEST`,
      `/BIN/PIPETEST`, `/BIN/SIGTEST`, `/BIN/COWTEST`, `/BIN/POLLTEST`, `open/read/write/close`,
      `readdir`, `spawn`, `fork`,
      `exec`, `waitpid`, `pipe`, `dup2`, `getpid`, `getppid`, `yield`,
      `mkdir`, `create`, `remove`, `kill`, `signal`, `pause`, `poll`, `select`
- [x] Запись файлов из ring 3: `O_WRONLY`, `O_CREAT`, `O_TRUNC`, `O_APPEND`;
      данные сбрасываются на FAT32 при `close` и выходе процесса
- [x] `/BIN/CORE` + отдельные `/BIN/<cmd>`: multi-call coreutils (`ls`, `cat`, `cp`, `mv`,
      `rm`, `mkdir`, `touch`, `write`, `append`, `echo`, `ps`, `pid`, `ppid`,
      `clear`); `cat` без аргументов читает stdin
- [x] User shell: `help`, `run`, `runbg`, `wait`, `exit`; остальные команды
      запускает через `fork` + `exec` и ждёт через `waitpid`
- [x] Интерактивный kernel shell: `help`, `info`, `mem`, `memtest`, `heap`,
      `heaptest`, `logo`, `uptime`, `echo`, `clear`, `fault`, `reboot`, `halt`
- [x] Tinker-логотип из fastfetch в ядре
- [x] Panic/halt и намеренный page fault с внятным дампом
- [x] Воспроизводимые релизы: `VERSION`, `CHANGELOG.md`, `make dist`, CI

## Сборка

Нужны `gcc`, `ld`, `make`, `curl`, `parted`, `mtools`, `xz-utils`.
Для запуска — `qemu-system-x86` и `qemu-system-gui`.

```bash
sudo apt install build-essential curl parted mtools xz-utils \
                 qemu-system-x86 qemu-system-gui

cd ~/TinkerOS

make                  # bootable GPT/ESP image: build/tinkeros.img
make kernel           # только ядро: build/tinkeros.elf
make loader           # только загрузчик: build/BOOTX64.EFI
make dist             # релизные файлы: build/dist/tinkeros-<version>-x86_64.*
make run              # QEMU + OVMF, окно
make run-headless     # QEMU + OVMF, serial в терминале (ввод тоже работает)
```

При первом `make run` Makefile сам скачает OVMF в `vendor/ovmf/`.
Для сборки образа OVMF не нужен. Ядро и загрузчик собираются без
стандартной библиотеки и без внешних runtime-зависимостей.

Проверено на QEMU + OVMF: прошивка определяется как `EFI64`,
загрузчик — `TinkerOS UEFI 0.23.0`, ядро получает карту памяти и
framebuffer, поднимает прерывания, входит в kernel shell и запускает
user-space shell `/BIN/SH`.

Если QEMU с `-enable-kvm -cpu host` зависает ещё до загрузчика, запускай
без KVM (как `make run`) или с `-cpu max`: это особенность связки
OVMF/KVM на некоторых хостах, к ядру отношения не имеет.

## Проверка

`make test-host` запускает тесты календаря и TinkFS на компьютере разработчика.
`make smoke` дважды загружает временную копию образа и проверяет ответы через COM1.
`make test` выполняет обе проверки. Нужны Python 3, QEMU, OVMF и инструменты сборки. Пример с установленной прошивкой

```bash
make test OVMF_CODE=/usr/share/OVMF/OVMF_CODE_4M.fd OVMF_VARS=/usr/share/OVMF/OVMF_VARS_4M.fd TEST_RAM=512M
```

В журнале `build/tinkeros.serial.log` остаётся вывод обеих загрузок. Для проверки календаря в тестовой машине я фиксирую дату на 29 февраля 2024 года. Тесты работают на чистом образе сборки.

## Запись на реальную флешку

> **Осторожно:** `dd` перезапишет всё на выбранном устройстве. Проверь
> имя диска (`lsblk`) несколько раз. Не пиши на `/dev/sda`, если это твой
> рабочий диск.

```bash
xz -dk tinkeros-0.23.0-x86_64.img.xz
sudo dd if=tinkeros-0.23.0-x86_64.img of=/dev/sdX bs=4M conv=fsync status=progress
```

Образ — GPT-диск с FAT32 EFI System Partition. UEFI firmware ищет на ней
`/EFI/BOOT/BOOTX64.EFI`. На реальном железе:

- выключи Secure Boot (загрузчик пока не подписан);
- включи UEFI-загрузку (CSM/Legacy не нужен);
- сначала проверь образ в QEMU/OVMF.

Загрузчик работает только на x86_64 UEFI. BIOS-вариант сознательно убран:
современное железо и так UEFI-only, а второй загрузчик — это ещё один
большой проект.

## Команды shell

```
help       список команд
info       версия ядра, uptime, память, HHDM
mem        статистика физического аллокатора
memtest    выделить, проверить и освободить одну страницу
heap       статистика кучи ядра (kmalloc/kfree)
diag       состояние диска, FAT32, TinkFS, таймера и памяти
date       календарное время прошивки с начала загрузки
tfs list   список файлов TinkFS
tfs sync   сохранить изменения на диск
heaptest   проверить kmalloc/kfree
disks      информация об ATA-диске
readsect N прочитать сектор N (hex-дамп)
ls [PATH]  список каталога (FAT32)
cat PATH   вывести файл (FAT32)
run PATH   загрузить и запустить ELF64-программу и дождаться выхода
runbg PATH запустить ELF64-программу в фоне
user       запустить user-space shell /BIN/SH
ps         список процессов и их CR3
wait PID   дождаться выхода процесса
logo       нарисовать Tinker-логотип
tink       list / info NAME / install NAME / remove NAME / installed
uptime     время с момента загрузки
echo TEXT  напечатать текст
clear      очистить экран
fault      намеренный page fault для проверки обработчика (debug)
reboot     сброс машины через 8042
halt       остановить CPU
```

Ввод принимается и с PS/2-клавиатуры, и с COM1, поэтому shell работает
и в графическом окне QEMU, и в `make run-headless` через терминал.

## User-space shell

`user` (или `run /bin/sh`) запускает `/BIN/SH` в ring 3. Он работает
поверх минимальной libc и syscall-интерфейса:

```
help       список команд
echo TEXT  напечатать текст
pid        pid текущего процесса
ppid       pid родительского процесса
ls [PATH]  список каталога
cat [PATH...]    вывести файлы или stdin без аргументов
write PATH TEXT  перезаписать файл строкой TEXT
append PATH TEXT дописать TEXT в конец файла
cp SRC DST       скопировать файл
mv SRC DST       переместить файл
mkdir PATH       создать каталог
touch PATH       создать пустой файл
rm PATH...       удалить файлы или пустые каталоги
run PATH [ARGS]  запустить ELF и дождаться выхода
runbg PATH [ARGS] запустить ELF в фоне и напечатать pid
wait PID         дождаться дочернего процесса
ps               список процессов
clear            очистить экран
exit             выйти в kernel shell
```

Конвейеры и перенаправление:

```
cmd1 ARGS | cmd2 ARGS | cmd3 ARGS   pipe между процессами
cmd ARGS > FILE                     перезаписать FILE выводом
cmd ARGS >> FILE                    дописать вывод в FILE
cmd ARGS < FILE                     подать FILE на stdin
```

Примеры: `ls /BIN | cat`, `ps | cat`, `echo hi | cat | cat`,
`echo hi > /TMP/X.TXT`, `cat < /TMP/X.TXT`, `cat /TMP/X.TXT | cat > /TMP/Y.TXT`,
`ls /BIN >> /TMP/LIST.TXT`. Каждая стадия конвейера — отдельный дочерний
процесс через `fork` + `exec`; shell подключает pipes/файлы к fd 0/1 через
`dup2`, закрывает свои копии и ждёт всех через `waitpid`.

Все команды кроме `help`, `run`, `runbg`, `wait` и `exit` — это
ELF-бинарник `/BIN/CORE`, который shell запускает дочерним процессом:
`fork`, затем `exec`, затем `waitpid`. Сам coreutils умеет работать как
`/BIN/CORE COMMAND [ARGS...]`. Демонстрация `fork`/`exec`/`waitpid` и кода
возврата — `run /bin/forktest`. Проверка pipe с блокировкой и большими
данными — `run /bin/pipetest`.

Например:

```text
tinker@tinkeros:/# user
TinkerOS user shell
tinker@tinkeros:~$ ls /BIN
27096 HELLO
31152 SH
45968 CORE
tinker@tinkeros:~$ cat /REPO/HELLO/HELLO.TXT
Hello from tink package
tinker@tinkeros:~$ write /TMP/NOTE.TXT hello from ring 3
tinker@tinkeros:~$ append /TMP/NOTE.TXT second line
tinker@tinkeros:~$ cat /TMP/NOTE.TXT
hello from ring 3
second line
tinker@tinkeros:~$ run /bin/hello
Hello from ELF!
tinker@tinkeros:~$ run /bin/core echo direct args
direct args
```

## Версии и релизы

Версия проекта хранится в одном месте — файле [`VERSION`](VERSION).
Makefile читает его и передаёт в сборку как `TINKEROS_VERSION` и
`LOADER_VERSION`, поэтому ядро, загрузчик и имена релизных файлов всегда
совпадают.

Правила простые:

1. Изменения описываются в [`CHANGELOG.md`](CHANGELOG.md) под заголовком
   `## [Unreleased]`.
2. Перед релизом этот раздел переименовывается в `## [X.Y.Z] - YYYY-MM-DD`,
   а `VERSION` получает тот же `X.Y.Z`.
3. Ставится аннотированный тег `vX.Y.Z` и создаётся GitHub Release.
   GitHub Actions (`.github/workflows/release.yml`) собирает образ из этого
   тега и сам прикрепляет артефакты и `SHA256SUMS`.
4. Прошлые версии не перезаписываются: тег и релиз остаются на месте,
   исходники любой версии GitHub отдаёт как `Source code (zip/tar.gz)`.

Всё это можно сделать одной командой:

```bash
# после правок кода, README и CHANGELOG
scripts/release.sh 0.4.0
```

Скрипт проверит наличие раздела `## [0.4.0]` в changelog, соберёт всё с
нуля, выполнит `make dist`, закоммитит изменения, поставит тег, запушит в
`origin` и создаст релиз через `gh release create`. Локально артефакты
всегда доступны в `build/dist/`.

Если тег уже запушен вручную, CI сделает релиз сам. Если нужно собрать
артефакты без публикации — `make dist`, если вместе с source/bundle для
бэкапа — `make backup`.

## Структура

```
TinkerOS/
├── VERSION                  единственный источник версии
├── CHANGELOG.md             история изменений и тексты релизов
├── LICENSE                  MIT
├── Makefile                 сборка ядра, загрузчика, образа и релиза
├── archive/
│   └── pre-git/             уцелевшие артефакты 0.1.0–0.2.0
├── scripts/
│   ├── release.sh           сборка, тег, push и GitHub Release
│   ├── package-release.sh   source tar + git bundle + BUILD-INFO + sums
│   └── changelog-notes.sh   notes для релиза из CHANGELOG.md
├── .github/workflows/
│   └── release.yml          сборка и публикация по тегу v*
├── include/tinkeros/
│   ├── boot_info.h          общий контракт загрузчика и ядра
│   └── syscall.h            ABI syscall'ов и struct'ы для user space
├── loader/
│   ├── efi.h                минимальные UEFI-структуры
│   ├── main.c               ELF-загрузчик, GOP, память, ExitBootServices
│   ├── page.c               свои page tables
│   ├── jump.S               переключение CR3 и вход в ядро
│   ├── string.c             memset/memcpy/... для загрузчика
│   └── loader.h
├── kernel/
│   ├── linker.ld            higher-half, отдельные PHDR
│   └── src/
│       ├── main.c           kmain: boot_info, инициализация, shell
│       ├── console.c/.h     общий вывод в serial + framebuffer
│       ├── fb.c/.h          framebuffer-консоль
│       ├── serial.c/.h      UART 16550 (COM1), TX и RX
│       ├── cpu.c/.h         CPUID
│       ├── gdt.c/.h         GDT, TSS, kernel stack
│       ├── gdt_flush.S      загрузка GDT
│       ├── interrupts.c/.h  IDT, PIC, PIT, исключения, IRQ dispatch
│       ├── isr.S            stubs исключений и IRQ
│       ├── timer.c/.h       PIT 100 Гц, ticks, uptime
│       ├── keyboard.c/.h    PS/2, scancode set 1, ring buffer
│       ├── pmm.c/.h         bitmap-аллокатор физических страниц
│       ├── vmm.c/.h         page tables: map/unmap, HHDM, higher-half
│       ├── heap.c/.h        kmalloc/kfree, free list
│       ├── ata.c/.h         ATA PIO: чтение/запись секторов
│       ├── gpt.c/.h         парсер GPT, поиск ESP
│       ├── fat32.c/.h       FAT32 read/write
│       ├── vfs.c/.h         виртуальная ФС поверх FAT32
│       ├── syscall.c/.h     SYSCALL/SYSRET, диспетчер
│       ├── syscall_entry.S  вход в syscall
│       ├── process.c/.h     таблица процессов
│       ├── scheduler.c/.h   round-robin, CR3 и kernel stack processes
│       ├── tink.c/.h        пакетный менеджер tink
│       ├── elf.c/.h         ELF64-загрузчик и запуск процессов
│       ├── shell.c/.h       интерактивный shell
│       ├── logo.c/.h        Tinker-логотип
│       ├── version.h        версия ядра
│       ├── panic.c/.h       panic и halt
│       ├── string.c/.h      memset/memcpy/memmove/strcmp/...
│       ├── io.h             port I/O
│       └── font8x8_basic.h  public domain шрифт
├── user/
│   ├── libc.c/.h            минимальная libc и обёртки syscall'ов
│   ├── crt0.S               вход _start: argc/argv и вызов main
│   ├── sh.c                 user-space shell
│   ├── coreutils.c          multi-call coreutils /BIN/CORE
│   ├── forktest.c           демонстрация fork/exec/waitpid
│   └── hello.c              демонстрационная ELF-программа
├── docs/
│   ├── architecture.md      как устроены загрузка, прерывания и память
│   ├── roadmap.md           план разработки
│   ├── boot-serial.log      serial-лог последней проверки
│   └── screenshot.png       скриншот framebuffer-консоли
└── vendor/                  скачанный OVMF (не коммитится)
```

## Ограничения текущей вехи

- Только UEFI x86_64, без BIOS и без ARM.
- Ранний direct map покрывает первые 64 ГиБ физической памяти.
- Физический аллокатор управляет только первыми 4 ГиБ.
- Корень на FAT32, TinkFS v1 на /tinkfs. До 32 файлов, всего 16 КиБ данных, без каталогов и журналирования.
- Прерывания идут через PIC; APIC/IOAPIC и SMP ещё нет.
- Планировщик одиноканальный: нет multicore, приоритетов и syscall-блокировок.
- Процессы изолированы по user PML4, но kernel half общий для всех.
- Запись файлов буферизуется в памяти процесса и сбрасывается на FAT32 при
  `close` или выходе; общего page cache и mmap пока нет.
- Нет `sigprocmask`/`SIGALRM`/`SIGPIPE`; COW-fork без `MAP_SHARED`.
- `exec` сначала собирает новый образ в staging address space, поэтому при
  ошибке старый процесс продолжает работу; при успехе выделяется новый
  kernel stack, а старый освобождается отложенно.
- Coreutils собраны одним multi-call бинарником `/BIN/CORE`, а не набором
  отдельных файлов.
- Инсталлятора, полноценной libc и GUI пока нет.

## Дорожная карта

1. **Загрузка и вывод** — сделано, со своим UEFI-загрузчиком.
2. **Прерывания** — сделано: GDT, TSS, IDT, PIC, PIT, исключения,
   PS/2-клавиатура.
3. **Память** — физический аллокатор, HHDM, map/unmap, W^X, куча,
   guard pages, stack canary; дальше — расширение адресных пространств.
4. **Драйверы** — ATA PIO готов; дальше PCI, AHCI, RTC, USB и сеть.
5. **Файловая система** — VFS и FAT32 read/write готовы; дальше своя ФС.
6. **Процессы** — ring 3, syscall, ELF64, вытесняющий планировщик,
   `fork`, `exec`, `waitpid`, signals, pipes и COW-fork готовы.
7. **User space** — libc, `/BIN/SH`, `argv`, `/BIN/CORE` и `/BIN/FORKTEST`
   готовы; дальше init и отдельные coreutils-бинарники.
8. **Реальное железо** — ACPI, APIC, USB, сеть, SMP.
9. **Дистрибутив** — пакетный менеджер, репозиторий, установщик, GUI.

Полный план с критериями готовности — в [`docs/roadmap.md`](docs/roadmap.md).

## Принципы

- Каждая веха заканчивается работающей системой, а не набором заготовок.
- Сначала простое и понятное, потом оптимизации.
- Никакого копирования кода без понимания: лучше меньше, но своё.
- Тесты и отладка — в QEMU; реальное железо — после стабильной вехи.

## Лицензия

MIT. См. [`LICENSE`](LICENSE). Шрифт `font8x8_basic.h` — public domain.
