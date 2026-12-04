# Архитектура TinkerOS

## Поток загрузки

```
UEFI firmware
    │
    │  ищет /EFI/BOOT/BOOTX64.EFI на FAT32 ESP
    ▼
BOOTX64.EFI (наш загрузчик)
    │  UEFI Simple File System: читает /EFI/TINKEROS/KERNEL.ELF
    │  разбирает ELF64, копирует PT_LOAD в физическую память
    │  GOP: выбирает 1280x800 и заполняет boot_framebuffer
    │  строит PML4/PDPT/PD и маппит identity, HHDM и ядро
    │  GetMemoryMap + ExitBootServices
    │  CR3 = наши page tables, свой стек
    ▼
kmain(struct boot_info *)  (0xffffffff80000000 + смещение)
    │
    ├─ console_init(info) → serial_init() + fb_init(info)
    ├─ проверка magic/version
    ├─ cpu_init() (CPUID)
    ├─ gdt_init() → своя GDT, TSS, kernel stack
    ├─ pmm_init(info) → bitmap физических страниц
    ├─ interrupts_init() → IDT, PIC remap, PIT 100 Гц, PS/2
    ├─ баннер, карта памяти, статистика
    ├─ interrupts_enable() (sti)
    └─ shell_run() — интерактивный shell, ждёт ввод в hlt
```

Загрузчик и ядро не linked вместе. Контракт — `include/tinkeros/boot_info.h`.
Ядро ничего не знает про UEFI: после `ExitBootServices` оно получает
обычную C-структуру и обычную физическую память.

## Загрузчик

`BOOTX64.EFI` — PE32+ EFI application, собранный нашим GCC и `ld -m
i386pep`. Он не использует `gnu-efi`, EDK2 headers или libc. В нём есть
только минимальные определения нужных UEFI-протоколов.

Что делает `loader/main.c`:

1. Инициализирует COM1 и печатает диагностику.
2. Через `EFI_LOADED_IMAGE_PROTOCOL` находит устройство, с которого
   загружен, и открывает на нём `EFI/TINKEROS/KERNEL.ELF`.
3. Читает файл целиком через `EFI_FILE_PROTOCOL`.
4. Проверяет ELF64: `ET_EXEC`, `EM_X86_64`, program headers.
5. Считает диапазон `PT_LOAD`, выделяет непрерывные страницы ниже 4 ГиБ,
   выравнивает физическую базу на 2 МиБ, обнуляет регион и копирует
   `p_filesz` байт каждого сегмента. `.bss` получается нулевым.
6. Через GOP выбирает режим 1280×800 (или 1024×768/800×600), заполняет
   `boot_framebuffer`; адрес framebuffer задаётся как `HHDM + physical`.
7. Выделяет пул page tables и строит:
   - identity map первых 64 ГиБ;
   - HHDM на `0xffff800000000000` для первых 64 ГиБ;
   - маппинг ядра по его фиксированному higher-half адресу.
8. Заполняет `boot_info`: magic/version, память, framebuffer, RSDP,
   физическую/виртуальную базу ядра, имя и версию загрузчика.
9. Вызывает `GetMemoryMap` и `ExitBootServices` (с retry по map key).
10. Делает `cli`, переключает `CR3`, ставит свой стек и прыгает в
    `kernel_entry` с `boot_info` в `RDI`.

Ошибки до `ExitBootServices` печатаются в serial и UEFI ConOut. После
выхода из boot services UEFI больше не вызывается.

## Адресное пространство

| Диапазон | Назначение |
|---|---|
| `0x0000000000000000` … `0x0000001000000000` | identity map первых 64 ГиБ |
| `0xffff800000000000` … `0xffff801000000000` | HHDM: физическая память |
| `0xffffffff80000000` | начало образа ядра (higher half) |
| `0xffffffff80000000` | `.text` (RX) |
| далее по страницам | `.rodata` (R), `.data/.bss` (RW) |
| `HHDM + framebuffer_phys` | MMIO framebuffer |

Ядро слинковано как `ET_EXEC` по фиксированному адресу, без релокаций.
Загрузчик копирует сегменты в физическую память и мапит их на те же
виртуальные адреса. Kernel entry передаётся из ELF, а не угадывается.

Page tables используют 2 МиБ huge pages. Для framebuffer-диапазона
выставляются `PCD|PWT` в identity и HHDM отображениях, чтобы MMIO не
попадал в write-back cache.

## `struct boot_info`

Главные поля:

- `magic`, `version`, `header_size` — проверка контракта.
- `memory_map[]` — карта UEFI в терминах TinkerOS (usable, reserved,
  ACPI, bootloader, kernel, framebuffer).
- `hhdm_offset` — база HHDM.
- `framebuffer` — адрес, размеры, pitch, bpp и маски каналов.
- `kernel_entry`, `kernel_physical_base`, `kernel_virtual_base`,
  `kernel_size`.
- `loader_physical_base`, `loader_size`, `loader_name`, `loader_version`.
- `rsdp_address` — физический адрес ACPI RSDP, если найден.

Загрузчик больше ничего не обещает: всё остальное ядро строит само.

## GDT, TSS и стек ядра

`gdt.c` собирает плоскую 64-битную модель:

| Селектор | Назначение |
|---|---|
| `0x00` | null |
| `0x08` | kernel code, DPL 0 |
| `0x10` | kernel data, DPL 0 |
| `0x18` | TSS (16 байт, 64-битный дескриптор) |

TSS нужен для `RSP0`: когда в будущем появится ring 3, CPU будет
переключать стек на это значение при входе в ядро.
`gdt_set_kernel_stack()` уже позволяет задать его. Сейчас ядро работает
на стеке, который выделил загрузчик.

## IDT, исключения и прерывания

- IDT — 256 записей, interrupt gate (`0x8e`).
- Векторы 0–31 — исключения CPU; 32–47 — IRQ после remap PIC на
  `0x20`/`0x28`; 48–255 — заглушка `isr_unknown`.
- Все stubs лежат в `isr.S`. Для векторов с error code CPU уже положил
  его на стек, для остальных stub кладёт ноль.
- `struct interrupt_frame` повторяет порядок push: r15…rax, vector,
  error, rip, cs, rflags, rsp, ss.
- При исключении `dump_exception()` печатает вектор, имя, error code,
  `CR2` для page fault, RIP/CS/RFLAGS/RSP/SS и все GPR, затем `hcf()`.
- IRQ0 — PIT, IRQ1 — PS/2 клавиатура, IRQ2 — cascade. PIC маскируется
  на всё, кроме этих линий.
- PIT программируется на 100 Гц; `timer_ticks()` и
  `timer_uptime_seconds()` читают счётчик.
- Обработчик IRQ обязан отправить EOI; сейчас всё выполняется на одном
  CPU с выключенными во время инициализации прерываниями, блокировок нет.
- `fault` в shell намеренно пишет в незамапленный адрес, чтобы проверить
  весь путь: IDT → stub → дамп → halt.

## Физическая память

`pmm.c` — bitmap на первые 4 ГиБ (1 048 576 страниц по 4 КиБ, 128 КиБ
bitmap). При инициализации:

1. Все страницы помечаются занятыми.
2. Страницы из регионов `BOOT_MEMORY_USABLE` помечаются свободными.
3. Первый 1 МиБ резервируется под firmware/BDA/VGA.
4. `pmm_alloc_page()` ищет свободную страницу от `search_hint`, при
   необходимости делает один оборот.
5. `pmm_free_page()` проверяет выравнивание и диапазон.

`pmm_total_pages()` возвращает число реально доступных страниц из карты
памяти, а не весь 4-гибибайтный диапазон, поэтому `mem` показывает
настоящий объём RAM. Доступ к физической странице идёт через HHDM:
`hhdm_offset + physical`.

## Виртуальная память и куча

`vmm.c` работает с page tables, которые построил загрузчик. Корень (PML4)
берётся из `CR3`, доступ к таблицам идёт через HHDM. `vmm_map_page()`
создаёт недостающие PML4/PDPT/PD/PT по пути, `vmm_unmap_page()` очищает
запись и делает `invlpg`. Флаги включают `PTE_WRITE` и `PTE_NX`, поэтому
heap-страницы получаются RW+NX (W^X для данных), а код остаётся RX.

Куча лежит в higher half сразу после образа ядра: база выравнивается на
2 МиБ, затем идёт 2 МиБ guard gap и 64 МиБ кучи (`0xffffffff80400000` на
текущей сборке). `heap_init()` маппит все страницы кучи через PMM и
создаёт один свободный блок. `kmalloc()`/`kfree()` — first-fit free list с
разбиением блоков и объединением соседних свободных.

`heap_stats()` отдаёт total/used/free/blocks; shell-команды `heap` и
`heaptest` проверяют аллокатор. `mem` учитывает страницы, занятые кучей.

Страницы сразу до и после кучи не маппятся: это guard pages, которые
ловят линейный overflow. Ядро компилируется с `-fstack-protector-strong`,
а `stack_protector.c` предоставляет `__stack_chk_guard` и
`__stack_chk_fail()`, вызывающий `panic()`.

## Блок-устройства и файловая система

`ata.c` — драйвер ATA PIO для primary master: IDENTIFY, чтение и запись
секторов по LBA28 через порты `0x1F0`–`0x1F7`/`0x3F6`. `disks` и
`readsect` в shell работают поверх него. На QEMU используется машина `pc`
(i440fx), где есть legacy IDE; на q35 нужен AHCI (в планах).

`gpt.c` читает GPT-заголовок (LBA 1) и таблицу разделов, ищет ESP по
type GUID `C12A7328-...`. `fat32.c` монтирует FAT32 на найденном
разделе: парсит BPB, FAT-цепочки и 8.3-записи каталогов, читает и пишет
файлы, создаёт/удаляет файлы и каталоги. `vfs.c` — тонкая обёртка:
`vfs_init`, `vfs_list`, `vfs_cat`, `vfs_mkdir`, `vfs_create`,
`vfs_write`, `vfs_append`, `vfs_remove`, `vfs_read_file`. Запись
длинных имён (LFN) пока не поддерживается.

## Ring 3 и системные вызовы

GDT содержит user-сегменты `GDT_USER_CODE` (0x30) и `GDT_USER_DATA` (0x28)
с DPL 3. TSS.rsp0 задаётся через `gdt_set_kernel_stack()` и указывает на
kernel stack текущего процесса. SYSCALL/SYSRET настраиваются один раз в
`syscall_init()` при загрузке через MSR (STAR, LSTAR, SFMASK, EFER.SCE).
Входной стаб `syscall_entry.S` сохраняет user RSP, RIP, RFLAGS и все
регистры аргументов на kernel stack процесса, переключается на него,
вызывает `syscall_dispatch()` и делает `sysretq`. Так как состояние лежит
на стеке процесса, вытеснение во время syscall не портит возврат.

Общий ABI вынесен в `include/tinkeros/syscall.h`. Диспетчер поддерживает
`SYS_WRITE`, `SYS_READ`, `SYS_OPEN`, `SYS_CLOSE`, `SYS_LSEEK`,
`SYS_GETPID`, `SYS_YIELD`, `SYS_SPAWN`, `SYS_READDIR`, `SYS_GETPROC`,
`SYS_MKDIR`, `SYS_CREATE`, `SYS_REMOVE`, `SYS_CLEAR`, `SYS_FORK`,
`SYS_EXEC`, `SYS_WAITPID`, `SYS_GETPPID`, `SYS_PIPE`, `SYS_DUP2`, `SYS_KILL`, `SYS_SIGNAL`, `SYS_SIGRETURN`,
`SYS_PAUSE`, `SYS_POLL`, `SYS_SELECT` и `SYS_EXIT`.
`SYS_READ` с консольным fd 0 читает клавиатуру или serial, `SYS_OPEN`
загружает файл через VFS и кладёт его в per-process таблицу открытых
файлов. Единый диспетчер `read_descriptor`/`write_descriptor` работает
с `PROCESS_FILE_CONSOLE`, `PROCESS_FILE_REGULAR`, `PROCESS_FILE_PIPE_READ`
и `PROCESS_FILE_PIPE_WRITE`. Для записи
`SYS_OPEN` принимает `TINKER_OPEN_WRITE`, `TINKER_OPEN_CREATE`,
`TINKER_OPEN_TRUNC` и `TINKER_OPEN_APPEND`, а `SYS_WRITE` с fd ≥ 3 меняет
буфер файла в памяти. `SYS_LSEEK` разрешает уходить за конец writable-файла;
следующая запись заполняет разрыв нулями. `SYS_SPAWN` принимает путь,
массив `argv` и флаг ожидания.

`SYS_PIPE` создаёт анонимный pipe: `pipe.c` держит таблицу `struct pipe`
с кольцевым буфером 4 КиБ, счётчиками `read_refs`/`write_refs`, и
возвращает два fd (чтение, запись). Чтение блокируется, если буфер пуст и
есть открытые write-концы; запись блокируется при полном буфере; когда
write-конец закрыт — EOF (read возвращает 0); когда нет read-концов —
ошибка записи. Процессы паркуются в `PROCESS_WAITING` с `wait_pipe`, а
`scheduler_wake_pipe()` будит их при записи, чтении и закрытии. `SYS_DUP2`
дублирует fd, закрывая целевой, и увеличивает счётчики pipe. При `fork`
pipe-fd наследуется с увеличением ссылок, `exec` не трогает таблицу, при
выходе процесса `process_close_files` снимает ссылки.

`elf.c` читает ELF64 через VFS, проверяет заголовок, маппит `PT_LOAD`
в отдельный user PML4 через `vmm_map_page_in()`, обнуляет BSS и строит
начальный user stack: строки аргументов, массив указателей, `NULL` и
`argc`. Затем на kernel stack процесса кладётся синтетический
`struct interrupt_frame`. Возврат из `isr_common` через `iretq` переводит
CPU в ring 3, а `user/crt0.S` читает `argc`/`argv`, вызывает
`main(argc, argv)` и завершает процесс с кодом возврата. SMAP отключается
в `syscall_init()`, чтобы ядро могло читать user-буферы.

`SYS_FORK` делает COW-fork через `vmm_clone_user_pml4_cow()`: intermediate
tables пересоздаются, kernel half остаётся общей, а user-страницы
шарятся read-only с software-битом `PTE_COW`; `pmm` ведёт счётчик ссылок
на физическую страницу. Первая запись в page-fault `vmm_handle_cow_fault`
копирует страницу (если ссылок > 1), `process_replace_page`,
`invlpg`, `vmm_tlb_flush`. Child получает свой kernel
stack, копию таблицы открытых файлов и синтетический frame с `rax = 0`;
parent видит pid child. `SYS_EXEC` собирает новый ELF в staging address
space, поэтому при ошибке старый образ не разрушается. При успехе
процесс получает новый PML4, новый kernel stack и frame на новом стеке,
после чего `syscall_entry.S` через `iretq` уходит прямо на entry point.
Старый стек освобождается отложенно, когда процесс уже работает на новом.

`SYS_WAITPID` ищет child по `parent_pid`, при необходимости переводит
parent в `WAITING` и просыпается по `wake_waiters()`. Вышедший процесс
становится zombie: user-страницы, PML4 и файлы освобождаются сразу, а
kernel stack и запись в таблице процессов — только после `waitpid`,
который копирует `exit_code`. `TINKER_WAIT_NOHANG` возвращает 0, если
child ещё работает. Процессы с `parent_pid == 0` (запущенные из kernel
shell) освобождаются автоматически.

Минимальная libc (`user/libc.c`) даёт обёртки syscall'ов, строки, вывод
чисел и `read_line()`. Поверх неё собраны `/BIN/HELLO`, `/BIN/SH`,
`/BIN/CORE`, отдельные `/BIN/<cmd>`, `/BIN/FORKTEST`, `/BIN/PIPETEST` и
`/BIN/SIGTEST`. User shell оставляет
себе `help`, `run`, `runbg`, `wait` и `exit`, а остальные команды
запускает дочерним процессом `/bin/<command>` через `fork`, `exec` и
`waitpid`, `argv[0]` = имя команды. Один и тот же multi-call `/BIN/CORE`
копируется в `/BIN/ls`, `/BIN/cat`, `/BIN/echo`, … и работает и отдельно,
и как `/BIN/CORE COMMAND`. Конвейеры `cmd1 | cmd2 | cmd3` и перенаправление
`>`, `>>`, `<`: каждая стадия — отдельный `fork` + `exec`, pipe/fd
подключается к fd 0/1 через `dup2`, shell закрывает свои копии и ждёт
всех детей `waitpid`. `cat` без аргументов читает stdin. `/BIN/CORE` — multi-call coreutils: `ls`, `cat`, `cp`, `mv`,
`rm`, `mkdir`, `touch`, `write`, `append`, `echo`, `ps`, `pid`, `ppid`,
`clear`; его можно вызвать и напрямую: `run /bin/core COMMAND ARGS`.
`/BIN/FORKTEST` проверяет `fork`, `waitpid` и код возврата 42,
`/BIN/PIPETEST` — блокирующий pipe на 20000 байт, `/BIN/SIGTEST` —
сигналы SIGINT/SIGTERM/SIGKILL. Из kernel shell
user space стартует командой `user` (синоним `sh`).

## Процессы и планировщик

`process.c` хранит до 16 процессов; pid 0 — kernel shell. У процесса есть
состояние (`READY`, `RUNNING`, `WAITING`, `EXITED`), kernel stack в куче,
свой PML4 и сохранённый interrupt frame. `run PATH` создаёт процесс и
переводит shell в `WAITING`, `runbg PATH` оставляет shell готовым, а
`wait PID` явно ждёт выхода выбранного процесса.

Планировщик в `scheduler.c` вызывается на каждом тике PIT (IRQ0) и на
`int $0xff` (вектор 255). Текущий frame сохраняется, выбирается следующий
`READY`-процесс по кругу, переключаются CR3, TSS.RSP0 и `syscall_kernel_rsp`.
При `SYS_EXIT` процесс помечается `EXITED`, просыпаются ожидающие его
процессы, закрываются файлы, освобождаются user-страницы и PML4; kernel
stack и запись в таблице остаются до `waitpid` или автоматического
reap для `parent_pid == 0`. `ps` печатает pid, состояние и физический
адрес CR3. Если таблица процессов заполнена, `process_alloc()` забирает
самый старый zombie. Таблица открытых файлов живёт в `struct process`
(16 fd: 0–2 консоль stdin/stdout/stderr, 3+ файлы и pipe-концы), при
`fork` она копируется с учётом типа дескриптора. При `close` и при
выходе процесса грязные буферы сбрасываются на FAT32 через
`vfs_write()`, после чего память файла освобождается.

## Консоль, serial и ввод

`console.c` — единая точка вывода: каждый символ уходит и в COM1, и в
framebuffer. `kprintf` поддерживает `%s %c %d %i %u %x %X %p`, включая
`%l` и `%z`. Framebuffer-консоль использует шрифт 8×8 с масштабом 2×,
хранит курсор в знакоместах и при переполнении сдвигает изображение
вверх на одну строку.

`serial.c` умеет и передавать, и принимать байты. `serial_trygetc()`
не блокирует. `keyboard.c` переводит scancode set 1 в ASCII, держит
Shift/Caps Lock и складывает символы в ring buffer; IRQ1 только
забирает байт из 8042 и будит shell.

`shell.c` ждёт символ из клавиатуры или serial, а если ввода нет —
выполняет `sti; hlt`. Поэтому в простое CPU не крутится в busy-loop.
Ввод с клавиатуры и serial равноправен: можно работать и в окне QEMU,
и в headless-терминале.

## Модули ядра

- `main.c` — `kmain`, приём `boot_info`, инициализация и вход в shell.
- `console.c` — единая точка вывода: serial + framebuffer.
- `serial.c` — UART 16550, COM1, TX polling и RX polling.
- `fb.c` — framebuffer-консоль: шрифт 8x8, масштаб 2x, скроллинг.
- `gdt.c` / `gdt_flush.S` — GDT, TSS и загрузка регистров.
- `interrupts.c` / `isr.S` — IDT, PIC, PIT, исключения, IRQ dispatch.
- `timer.c` — тики PIT и uptime.
- `keyboard.c` — PS/2, set 1, ring buffer.
- `pmm.c` — bitmap-аллокатор физических страниц.
- `shell.c` — kernel shell: команды, ввод, запуск user space.
- `syscall.c` / `syscall_entry.S` — MSR, SYSCALL-стаб и диспетчер.
- `elf.c` — ELF64-загрузчик, spawn и exec со staging-образом.
- `scheduler.c` — round-robin, переключение CR3/стека, zombie и reap.
- `process.c` — таблица процессов, страницы, файлы и копирование при fork.
- `pipe.c` — анонимные pipes, кольцевой буфер и счётчики ссылок.
- `signal.c` — сигналы, handler table, `sigframe`, доставка и `sigreturn`.
- `vfs.c` / `fat32.c` — VFS и FAT32 read/write.
- `pmm.c` / `vmm.c` / `heap.c` — физическая и виртуальная память, куча.
- `ata.c` — ATA PIO.
- `logo.c` — Tinker-логотип из fastfetch.
- `cpu.c` — CPUID: vendor и brand.
- `panic.c` — `panic()` с сообщением и `hcf()`.
- `string.c` — минимальный libc для freestanding-кода.

## Соглашения

- Никаких стандартных библиотек и системных вызовов хоста.
- Ядро: `-ffreestanding`, `-mcmodel=kernel`, `-mno-red-zone`.
- Загрузчик: `-ffreestanding`, `-fshort-wchar`, `-mno-red-zone`,
  PE32+ target `i386pep`.
- FPU/SIMD пока запрещены (`-mno-sse`, `-mno-80387`): их надо
  сохранять/восстанавливать при переключении задач.
- Вывод только через `kprintf`/`console_*`, чтобы serial и экран не
  расходились.
- Загрузчик не вызывает UEFI после `ExitBootServices`.
- Прерывания выключены на время инициализации и включаются перед shell.

## Ограничения и следующий шаг

- identity/HHDM покрывают первые 64 ГиБ; PMM управляет первыми 4 ГиБ.
- Файлы пишутся через буфер процесса; общего page cache, mmap и
  конкурентного доступа нескольких процессов к одному файлу пока нет.
- COW-fork: `fork` шарит read-only `PTE_COW`-страницы с per-page refcount,
  копия по первой записи; нет write-sharing; `exec` пересобирает образ.
- `poll`/`select` не используют `scheduler_wake_pipe` для парковки;
  блокирующий poll делает `scheduler_yield` + пересканирование (busy),
  console-POLLIN не паркует на IRQ.
- Нет `sigprocmask`/`sigsuspend`, `sigaction`-структур, `SIGALRM`, `SIGSTOP`
  stopping, `SIGPIPE`, проверок прав в `kill`. Pipes анонимные и без `O_NONBLOCK`; нет именованных
  pipes (FIFO) и `poll`/`select`.
- Coreutils — один исходник `coreutils.c`, собирается в multi-call
  `/BIN/CORE` и копируется в отдельные `/BIN/<cmd>`.
- Kernel half общий для всех процессов; user half изолирован по PML4.
- PIC вместо APIC/IOAPIC; SMP, AHCI, RTC и USB ещё нет.
- `tink` работает поверх FAT32, своей ФС пока нет.
- Secure Boot не поддерживается: загрузчик не подписан.
- Инсталлятора, полноценной libc и GUI пока нет.

Следующий шаг: своя ФС, `poll`/`select`, отдельные
coreutils-бинарники,
затем своя ФС, installer, APIC/SMP и framebuffer GUI.
