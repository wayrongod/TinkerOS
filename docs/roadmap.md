# TinkerOS: план разработки

Цель — своя Unix-подобная ОС для x86_64, которая загружается на реальном
железе, имеет процессы, файловую систему, user space и пакетный менеджер.
Идём вехами: каждая должна заканчиваться системой, которую можно запустить.

Рабочая версия — 0.23.0: вехи 1–2, 4 (ATA PIO), 5 (VFS + FAT32 read/write),
6 (ring 3, syscall, ELF64, вытесняющий планировщик, per-process PML4,
`fork`/`exec`/`waitpid`) и 9 (`tink`) готовы; pipes и shell-конвейеры готовы; из вехи 3 готовы физический
аллокатор, HHDM, map/unmap, W^X, `kmalloc`/`kfree`, guard pages и stack
canary; из вехи 7 готовы минимальная libc, user-space shell `/BIN/SH`,
`argc`/`argv`, запись файлов и coreutils `/BIN/CORE`. Дальше — TinkFS-as-root/раздел, installer, APIC/SMP и GUI.

## Веха 1. Загрузка и вывод

- [x] Свой UEFI-загрузчик `BOOTX64.EFI` без Limine/GRUB/gnu-efi
- [x] Свой `struct boot_info` как контракт загрузчика и ядра
- [x] ELF64-загрузчик: `PT_LOAD`, zero-fill, higher-half
- [x] Свои page tables: identity map, HHDM, маппинг ядра
- [x] `ExitBootServices`, `CR3`, передача управления в `kmain`
- [x] Serial COM1
- [x] Framebuffer-консоль, шрифт, скроллинг
- [x] `kprintf`
- [x] Карта памяти UEFI, HHDM, RSDP, CPUID
- [x] GPT/ESP-образ для QEMU и реальной флешки
- [x] Вывод в QEMU на экран и в serial одновременно

**Готово, когда:** `make run` показывает баннер, `make run-headless` печатает
его в терминал. Проверено в QEMU/OVMF.

## Веха 2. Исключения и прерывания

- [x] Своя GDT и TSS (нужен для ring 3 и IST)
- [x] IDT на 256 векторов
- [x] Обработчики исключений с дампом регистров и `CR2`
- [x] PIC remap (векторы `0x20`/`0x28`)
- [x] PIT: системный тик 100 Гц, uptime
- [x] PS/2 клавиатура (scancode set 1) и ввод с serial
- [x] `sti/cli`, обработка IRQ0/IRQ1/IRQ2
- [x] Свой kernel stack вместо стека UEFI
- [x] Интерактивный kernel shell `tinksh` с командами
- [x] Tinker-логотип и намеренный page fault для проверки обработчика

**Готово, когда:** деление на ноль и page fault печатают внятный дамп,
клавиатура выводит символы, таймер считает секунды. Проверено в
QEMU/OVMF: `help`, `mem`, `memtest`, `uptime`, `pkg list`, ввод с
клавиатуры и serial, page fault с корректным `CR2`.

## Веха 3. Управление памятью

- [x] Физический аллокатор (bitmap, страницы 4 КиБ, первые 4 ГиБ)
- [x] HHDM для доступа к физической памяти
- [x] map/unmap с созданием недостающих таблиц и `invlpg`
- [x] W^X для данных кучи: heap-страницы RW+NX
- [x] `kmalloc`/`kfree` (first-fit free list, 16 байт, объединение блоков)
- [x] Guard pages вокруг кучи и `-fstack-protector-strong`
- [x] Stack canary через глобальный guard, стабильный при смене CR3
- [ ] Расширение page tables за пределы ранних 64 ГиБ
- [x] Отдельные адресные пространства для процессов

**Готово, когда:** можно выделить/освободить память, намеренно словить
page fault, ядро переживает нагрузочный тест аллокатора. Проверено:
`heap` и `heaptest` в shell, page fault с корректным `CR2`. Guard pages,
canary и per-process пространства готовы. Осталось: расширение таблиц
за пределы ранних 64 ГиБ.

## Веха 4. Драйверы

- [x] ATA PIO (чтение/запись секторов LBA28)
- [ ] PCI enumeration
- [ ] AHCI
- [ ] Таймер (PIT/HPET/TSC)
- [x] Календарное время через UEFI GetTime и PIT, команда `date`
- [ ] Повторная синхронизация с RTC во время работы
- [ ] Последовательный порт как устройство
- [ ] Framebuffer как устройство, несколько консолей
- [ ] UEFI GOP для смены режима на реальном железе

**Готово, когда:** читаем и пишем секторы диска, определяется железо в QEMU.

## Веха 5. Файловая система

- [x] VFS-слой (`vfs_init`, `vfs_list`, `vfs_cat`)
- [x] FAT32 read/write на ESP (GPT-поиск раздела, BPB, FAT-цепочки, 8.3,
  создание/удаление файлов и каталогов)
- [x] `tink` работает поверх FAT32
- [x] **TinkFS**: своя ФС, `tinkfs`, `tinkfs_sync`, `/TINKFS.TFS`.
- [x] TinkFS через VFS `/tinkfs`.
- [ ] TinkFS как корневая `/`.
- [ ] TinkFS на отдельном GPT-разделе.: суперблок, inode, каталоги, bitmap
- [ ] Монтирование, пути, права
- [ ] Утилита `fsck`

**Готово, когда:** создаём файлы и каталоги, переживаем перезагрузку.

## Веха 6. Процессы и системные вызовы

- [x] Ring 3: user-сегменты, TSS (RSP0), user-страницы с PTE_USER
- [x] `SYSCALL`/`SYSRET`, общий ABI в `include/tinkeros/syscall.h`
- [x] `SYS_WRITE`, `SYS_READ`, `SYS_OPEN`, `SYS_CLOSE`, `SYS_LSEEK`,
      `SYS_GETPID`, `SYS_YIELD`, `SYS_SPAWN`, `SYS_READDIR`, `SYS_GETPROC`,
      `SYS_MKDIR`, `SYS_CREATE`, `SYS_REMOVE`, `SYS_CLEAR`, `SYS_EXIT`
- [x] Per-process таблица открытых файлов с очисткой при выходе
- [x] ELF64-загрузчик (`run PATH`, `runbg PATH`)
- [x] Вытесняющий round-robin планировщик на PIT и `int $0xff`
- [x] Per-process CR3, kernel stack и сохранённый interrupt frame
- [x] `wait PID`, `exit` через `SYS_EXIT`, `ps`
- [x] Запись файлов через syscall (`open` с `O_WRONLY`/`O_CREAT`,
      `O_TRUNC`/`O_APPEND`, сброс буфера на FAT32 при `close`)
- [x] `argc`/`argv`: ядро строит user stack, `crt0.S` вызывает
      `main(argc, argv)`, `SYS_SPAWN` принимает массив аргументов
- [x] `SYS_FORK`: копирование user PML4 и страниц, child возвращает 0
- [x] `SYS_EXEC`: staging-образ, новый PML4 и kernel stack, переход на entry
- [x] `SYS_WAITPID`, `TINKER_WAIT_NOHANG`, `SYS_GETPPID`, zombie и reap
- [x] Анонимные pipe (`SYS_PIPE`), блокирующие read/write, EOF,
      `SYS_DUP2`, shell pipelines и redirection (`|`, `>`, `>>`, `<`)
- [x] Сигналы: `SYS_KILL`, `SYS_SIGNAL`, `SYS_SIGRETURN`, `SYS_PAUSE`,
      handler table, safe user delivery через `sigframe`+trampoline,
      `SIGKILL`/`SIGTERM`, `/BIN/SIGTEST`, `kill`.

**Готово, когда:** две пользовательские программы работают одновременно,
shell запускает внешние команды. Проверено в QEMU/OVMF: `run /bin/hello`,
`runbg /bin/work`, `ps`, `wait 1`, возврат в shell после выхода процесса;
user-space `/BIN/SH` читает файлы, создаёт каталоги, принимает `argv`,
делает `fork` + `exec` и ждёт `/BIN/CORE` через `waitpid`. `/BIN/FORKTEST`
проверяет код возврата 42.

## Веха 7. User space

- [x] Своя минимальная libc (`user/libc.c`)
- [x] User-space shell `/BIN/SH` с базовыми командами
- [x] `open`/`read`/`write`/`close`/`readdir`/`spawn`/`fork`/`exec`/
      `waitpid`/`getpid`/`getppid`/`yield`
- [x] Запись файлов из user space
- [x] `argc`/`argv` и запуск программ с аргументами
- [x] coreutils `/BIN/CORE`: `ls`, `cat`, `cp`, `mv`, `rm`, `mkdir`,
      `touch`, `write`, `append`, `echo`, `ps`, `pid`, `ppid`, `clear`
- [x] `/BIN/FORKTEST` — проверка `fork`/`waitpid` и кода возврата
- [ ] `init` и автоматический старт user space при загрузке
- [x] Отдельные coreutils-бинарники `/BIN/<cmd>` + `/BIN/CORE`.
- [ ] Редактор, компилятор (tinycc/порт gcc)
- [ ] Динамический линкер

**Готово, когда:** система загружается в многопользовательский режим и
позволяет работать без хостовой ОС.

## Веха 8. Реальное железо

- [x] UEFI-загрузка с ESP (свой `BOOTX64.EFI`)
- [ ] Проверка на реальном ноутбуке/десктопе
- [ ] ACPI: MADT, FADT, AML (минимум)
- [ ] APIC/x2APIC, IOAPIC
- [ ] SMP: запуск application processors
- [ ] USB (xHCI) клавиатура/мышь
- [ ] Сеть: e1000/rtl8139, затем virtio
- [ ] Энергосбережение, reboot/shutdown

**Готово, когда:** загружается с USB на ноутбуке/десктопе, работает
клавиатура, диск и сеть.

## Веха 9. Дистрибутив

- [x] Пакетный менеджер `tink` (list/info/install/remove/installed)
- [ ] Пакетный формат и подписи
- [ ] Репозиторий и подписи
- [ ] Установщик на диск
- [ ] Обновления и откат
- [ ] Документация и SDK

**Готово, когда:** можно установить TinkerOS на чистый диск и получить
рабочую систему с пакетами.

## Порядок работы

1. Одна веха — одна ветка/серия коммитов.
2. Перед сложной подсистемой — минимальный работающий прототип.
3. Отладка: QEMU + GDB (`-s -S`), serial-логи, затем реальное железо.
4. Не тащить код без лицензионной совместимости и понимания.

## Полезные источники

- OSDev Wiki: <https://wiki.osdev.org>
- UEFI Specification: <https://uefi.org/specifications>
- Intel SDM и AMD APM
- `Writing an OS in Rust` (идеи, даже если пишем на C)
- Исходники Linux, xv6, SerenityOS, Redox — как справочники, не как копипаста
