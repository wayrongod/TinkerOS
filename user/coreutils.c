#include "libc.h"

static const char *path_basename(const char *path) {
    const char *name = path;
    for (const char *cursor = path; *cursor != '\0'; cursor++) {
        if (*cursor == '/') {
            name = cursor + 1;
        }
    }
    return name;
}

static void out(const char *text) {
    sys_write(1, text, strlen(text));
}

static int write_all(int fd, const char *data, size_t length) {
    while (length > 0) {
        long written = sys_write(fd, data, length);
        if (written <= 0) {
            return -1;
        }
        data += written;
        length -= (size_t)written;
    }
    return 0;
}

static int write_joined(int fd, int argc, char **argv, int start) {
    int first = 1;
    for (int i = start; i < argc; i++) {
        if (!first && write_all(fd, " ", 1) < 0) {
            return -1;
        }
        if (write_all(fd, argv[i], strlen(argv[i])) < 0) {
            return -1;
        }
        first = 0;
    }
    return write_all(fd, "\n", 1);
}

static int command_ls(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/";
    for (size_t index = 0;; index++) {
        struct tinker_dirent entry;
        long result = sys_readdir(path, index, &entry);
        if (result < 0) {
            puts("ls: read error");
            return 1;
        }
        if (result == 0) {
            return 0;
        }
        if (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
            continue;
        }
        if (entry.attr & TINKER_ATTR_DIRECTORY) {
            out("<dir> ");
            puts(entry.name);
        } else {
            print_uint(entry.size);
            putchar(' ');
            puts(entry.name);
        }
    }
}

static int copy_stream(long fd) {
    char buffer[512];
    for (;;) {
        long count = sys_read(fd, buffer, sizeof(buffer));
        if (count < 0) {
            puts("cat: read error");
            return 1;
        }
        if (count == 0) {
            return 0;
        }
        if (write_all(1, buffer, (size_t)count) < 0) {
            return 1;
        }
    }
}

static int command_cat(int argc, char **argv) {
    if (argc < 2) {
        return copy_stream(0);
    }

    int status = 0;
    for (int i = 1; i < argc; i++) {
        long fd = sys_open(argv[i], TINKER_OPEN_READ);
        if (fd < 0) {
            puts("cat: cannot open file");
            status = 1;
            continue;
        }
        if (copy_stream(fd) != 0) {
            status = 1;
        }
        sys_close(fd);
    }
    return status;
}

static int copy_file(const char *source, const char *destination) {
    long input = sys_open(source, TINKER_OPEN_READ);
    if (input < 0) {
        return -1;
    }

    long output = sys_open(destination, TINKER_OPEN_WRITE
                                       | TINKER_OPEN_CREATE
                                       | TINKER_OPEN_TRUNC);
    if (output < 0) {
        sys_close(input);
        return -1;
    }

    char buffer[512];
    int result = 0;
    for (;;) {
        long count = sys_read(input, buffer, sizeof(buffer));
        if (count < 0) {
            result = -1;
            break;
        }
        if (count == 0) {
            break;
        }
        if (write_all(output, buffer, (size_t)count) < 0) {
            result = -1;
            break;
        }
    }

    if (sys_close(input) < 0) {
        result = -1;
    }
    if (sys_close(output) < 0) {
        result = -1;
    }
    return result;
}

static int command_cp(int argc, char **argv, int move) {
    if (argc < 3) {
        puts(move ? "usage: mv SRC DST" : "usage: cp SRC DST");
        return 1;
    }
    if (copy_file(argv[1], argv[2]) < 0) {
        puts(move ? "mv: failed" : "cp: failed");
        return 1;
    }
    if (move && sys_remove(argv[1]) < 0) {
        puts("mv: failed to remove source");
        return 1;
    }
    return 0;
}

static int command_remove(int argc, char **argv) {
    if (argc < 2) {
        puts("usage: rm PATH...");
        return 1;
    }
    int status = 0;
    for (int i = 1; i < argc; i++) {
        if (sys_remove(argv[i]) < 0) {
            out("rm: cannot remove ");
            puts(argv[i]);
            status = 1;
        }
    }
    return status;
}

static int command_mkdir(int argc, char **argv) {
    if (argc < 2) {
        puts("usage: mkdir PATH...");
        return 1;
    }
    int status = 0;
    for (int i = 1; i < argc; i++) {
        if (sys_mkdir(argv[i]) < 0) {
            out("mkdir: failed ");
            puts(argv[i]);
            status = 1;
        }
    }
    return status;
}

static int command_touch(int argc, char **argv) {
    if (argc < 2) {
        puts("usage: touch PATH...");
        return 1;
    }
    int status = 0;
    for (int i = 1; i < argc; i++) {
        if (sys_create(argv[i]) < 0) {
            out("touch: failed ");
            puts(argv[i]);
            status = 1;
        }
    }
    return status;
}

static int command_write(int argc, char **argv, int append) {
    if (argc < 3) {
        puts(append ? "usage: append PATH TEXT"
                    : "usage: write PATH TEXT");
        return 1;
    }

    int flags = TINKER_OPEN_WRITE | TINKER_OPEN_CREATE;
    flags |= append ? TINKER_OPEN_APPEND : TINKER_OPEN_TRUNC;

    long fd = sys_open(argv[1], flags);
    if (fd < 0) {
        puts("write: cannot open file");
        return 1;
    }

    int result = write_joined(fd, argc, argv, 2);
    if (sys_close(fd) < 0) {
        result = -1;
    }
    if (result < 0) {
        puts("write: failed");
        return 1;
    }
    return 0;
}

static const char *state_name(int state) {
    switch (state) {
        case TINKER_PROCESS_READY:
            return "ready";
        case TINKER_PROCESS_RUNNING:
            return "running";
        case TINKER_PROCESS_WAITING:
            return "waiting";
        case TINKER_PROCESS_EXITED:
            return "exited";
        default:
            return "free";
    }
}

static int command_ps(int argc, char **argv) {
    (void)argc;
    (void)argv;
    puts("PID STATE NAME CR3");
    for (size_t index = 0; index < 16; index++) {
        struct tinker_procinfo info;
        long result = sys_getproc(index, &info);
        if (result <= 0) {
            continue;
        }
        print_uint((uint64_t)info.pid);
        putchar(' ');
        out(state_name(info.state));
        putchar(' ');
        out(info.name);
        putchar(' ');
        print_hex(info.pml4);
        putchar('\n');
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 1 || argv[0] == NULL) {
        puts("coreutils: no command");
        return 1;
    }

    const char *name = path_basename(argv[0]);
    if (strcmp(name, "core") == 0 || strcmp(name, "coreutils") == 0) {
        if (argc < 2) {
            puts("usage: coreutils COMMAND [ARGS...]");
            return 1;
        }
        argc--;
        argv++;
        name = path_basename(argv[0]);
    }

    if (strcmp(name, "ls") == 0) {
        return command_ls(argc, argv);
    }
    if (strcmp(name, "cat") == 0) {
        return command_cat(argc, argv);
    }
    if (strcmp(name, "cp") == 0) {
        return command_cp(argc, argv, 0);
    }
    if (strcmp(name, "mv") == 0) {
        return command_cp(argc, argv, 1);
    }
    if (strcmp(name, "rm") == 0) {
        return command_remove(argc, argv);
    }
    if (strcmp(name, "mkdir") == 0) {
        return command_mkdir(argc, argv);
    }
    if (strcmp(name, "touch") == 0) {
        return command_touch(argc, argv);
    }
    if (strcmp(name, "write") == 0) {
        return command_write(argc, argv, 0);
    }
    if (strcmp(name, "append") == 0) {
        return command_write(argc, argv, 1);
    }
    if (strcmp(name, "echo") == 0) {
        if (write_joined(1, argc, argv, 1) < 0) {
            return 1;
        }
        return 0;
    }
    if (strcmp(name, "ps") == 0) {
        return command_ps(argc, argv);
    }
    if (strcmp(name, "pid") == 0) {
        print_uint((uint64_t)sys_getpid());
        putchar('\n');
        return 0;
    }
    if (strcmp(name, "ppid") == 0) {
        print_uint((uint64_t)sys_getppid());
        putchar('\n');
        return 0;
    }
    if (strcmp(name, "kill") == 0) {
        if (argc < 2) {
            puts("usage: kill PID [SIG]");
            return 1;
        }
        int kpid = 0;
        for (const char *c = argv[1]; *c != '\0'; c++) {
            if (*c < '0' || *c > '9') { return 1; }
            kpid = kpid * 10 + (*c - '0');
        }
        int sig = argc > 2 ? 0 : SIGTERM;
        if (argc > 2) {
            for (const char *c = argv[2]; *c != '\0'; c++) {
                if (*c < '0' || *c > '9') { return 1; }
                sig = sig * 10 + (*c - '0');
            }
        }
        if (sys_kill(kpid, sig) < 0) {
            puts("kill: failed");
            return 1;
        }
        return 0;
    }
    if (strcmp(name, "clear") == 0) {
        return sys_clear() < 0 ? 1 : 0;
    }

    out("coreutils: unknown command ");
    puts(name);
    return 127;
}
