#include "libc.h"

#define LINE_SIZE 128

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

static char *skip_spaces(char *text) {
    while (*text == ' ') {
        text++;
    }
    return text;
}

static char *next_argument(char **cursor) {
    char *text = skip_spaces(*cursor);
    if (*text == '\0') {
        *cursor = text;
        return NULL;
    }

    char *argument = text;
    while (*text != '\0' && *text != ' ') {
        text++;
    }
    if (*text != '\0') {
        *text = '\0';
        text++;
    }

    *cursor = text;
    return argument;
}

static void command_ls(const char *path) {
    if (path == NULL || path[0] == '\0') {
        path = "/";
    }

    for (size_t index = 0;; index++) {
        struct tinker_dirent entry;
        long result = sys_readdir(path, index, &entry);
        if (result < 0) {
            puts("ls: read error");
            return;
        }
        if (result == 0) {
            return;
        }
        if (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
            continue;
        }

        if (entry.attr & TINKER_ATTR_DIRECTORY) {
            puts(entry.name);
        } else {
            print_uint(entry.size);
            putchar(' ');
            puts(entry.name);
        }
    }
}

static void command_cat(const char *path) {
    if (path == NULL || path[0] == '\0') {
        puts("usage: cat PATH");
        return;
    }

    long fd = sys_open(path, TINKER_OPEN_READ);
    if (fd < 0) {
        puts("cat: cannot open file");
        return;
    }

    char buffer[128];
    for (;;) {
        long count = sys_read(fd, buffer, sizeof(buffer));
        if (count < 0) {
            puts("cat: read error");
            break;
        }
        if (count == 0) {
            break;
        }
        sys_write(1, buffer, (size_t)count);
    }
    sys_close(fd);
}

static void command_write(const char *path, const char *text, int append) {
    if (path == NULL || text == NULL) {
        puts(append ? "usage: append PATH TEXT" : "usage: write PATH TEXT");
        return;
    }

    int flags = TINKER_OPEN_WRITE | TINKER_OPEN_CREATE;
    flags |= append ? TINKER_OPEN_APPEND : TINKER_OPEN_TRUNC;

    long fd = sys_open(path, flags);
    if (fd < 0) {
        puts("write: cannot open file");
        return;
    }

    size_t length = strlen(text);
    long written = sys_write(fd, text, length);
    if (written == (long)length) {
        written = sys_write(fd, "\n", 1);
        if (written == 1) {
            written = (long)length;
        }
    }

    if (sys_close(fd) < 0 || written != (long)length) {
        puts("write: failed");
    }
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
        if (sys_write(output, buffer, (size_t)count) != count) {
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

static void command_cp(const char *source, const char *destination, int move) {
    if (source == NULL || destination == NULL) {
        puts(move ? "usage: mv SRC DST" : "usage: cp SRC DST");
        return;
    }
    if (copy_file(source, destination) < 0) {
        puts(move ? "mv: failed" : "cp: failed");
        return;
    }
    if (move && sys_remove(source) < 0) {
        puts("mv: failed to remove source");
    }
}

static void command_ps(void) {
    puts("PID STATE NAME CR3");
    for (size_t index = 0; index < 16; index++) {
        struct tinker_procinfo info;
        long result = sys_getproc(index, &info);
        if (result <= 0) {
            continue;
        }
        print_uint((uint64_t)info.pid);
        putchar(' ');
        sys_write(1, state_name(info.state), strlen(state_name(info.state)));
        putchar(' ');
        sys_write(1, info.name, strlen(info.name));
        putchar(' ');
        print_hex(info.pml4);
        putchar('\n');
    }
}

static void command_help(void) {
    puts("Commands:");
    puts("  help       this message");
    puts("  echo TEXT  print text");
    puts("  pid        current process id");
    puts("  ls [PATH]  list directory");
    puts("  cat PATH   print file");
    puts("  write PATH TEXT  overwrite file with TEXT");
    puts("  append PATH TEXT append TEXT to file");
    puts("  cp SRC DST copy file");
    puts("  mv SRC DST move file");
    puts("  mkdir PATH create directory");
    puts("  touch PATH create empty file");
    puts("  rm PATH    remove file");
    puts("  run PATH   run an ELF program and wait");
    puts("  runbg PATH run an ELF program in background");
    puts("  ps         list processes");
    puts("  clear      clear the screen");
    puts("  exit       leave the user shell");
}

static void execute_command(char *line) {
    char *cursor = line;
    char *command = next_argument(&cursor);
    if (command == NULL) {
        return;
    }

    if (strcmp(command, "help") == 0) {
        command_help();
    } else if (strcmp(command, "echo") == 0) {
        puts(skip_spaces(cursor));
    } else if (strcmp(command, "pid") == 0) {
        print_uint((uint64_t)sys_getpid());
        putchar('\n');
    } else if (strcmp(command, "ls") == 0) {
        command_ls(next_argument(&cursor));
    } else if (strcmp(command, "cat") == 0) {
        command_cat(next_argument(&cursor));
    } else if (strcmp(command, "write") == 0) {
        char *path = next_argument(&cursor);
        char *text = skip_spaces(cursor);
        command_write(path, text, 0);
    } else if (strcmp(command, "append") == 0) {
        char *path = next_argument(&cursor);
        char *text = skip_spaces(cursor);
        command_write(path, text, 1);
    } else if (strcmp(command, "cp") == 0) {
        char *source = next_argument(&cursor);
        char *destination = next_argument(&cursor);
        command_cp(source, destination, 0);
    } else if (strcmp(command, "mv") == 0) {
        char *source = next_argument(&cursor);
        char *destination = next_argument(&cursor);
        command_cp(source, destination, 1);
    } else if (strcmp(command, "mkdir") == 0) {
        const char *path = next_argument(&cursor);
        if (path == NULL || sys_mkdir(path) < 0) {
            puts("mkdir: failed");
        }
    } else if (strcmp(command, "touch") == 0) {
        const char *path = next_argument(&cursor);
        if (path == NULL || sys_create(path) < 0) {
            puts("touch: failed");
        }
    } else if (strcmp(command, "rm") == 0) {
        const char *path = next_argument(&cursor);
        if (path == NULL || sys_remove(path) < 0) {
            puts("rm: failed");
        }
    } else if (strcmp(command, "run") == 0) {
        const char *path = next_argument(&cursor);
        if (path == NULL) {
            puts("usage: run PATH");
        } else if (sys_spawn(path, 1) < 0) {
            puts("run: failed");
        }
    } else if (strcmp(command, "runbg") == 0) {
        const char *path = next_argument(&cursor);
        if (path == NULL) {
            puts("usage: runbg PATH");
        } else if (sys_spawn(path, 0) < 0) {
            puts("runbg: failed");
        }
    } else if (strcmp(command, "ps") == 0) {
        command_ps();
    } else if (strcmp(command, "clear") == 0) {
        sys_clear();
    } else if (strcmp(command, "exit") == 0) {
        sys_exit(0);
    } else {
        puts("sh: command not found");
    }
}

void _start(void) {
    puts("TinkerOS user shell");
    puts("Type 'help' for commands.");

    char line[LINE_SIZE];
    for (;;) {
        const char *prompt = "tinker@tinkeros:~$ ";
        sys_write(1, prompt, strlen(prompt));
        if (read_line(line, sizeof(line)) < 0) {
            sys_exit(1);
        }
        execute_command(line);
    }
}
