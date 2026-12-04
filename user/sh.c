#include "libc.h"

#define LINE_SIZE 256
#define ARG_MAX 16

static void out(const char *text) {
    sys_write(1, text, strlen(text));
}

static void command_help(void) {
    puts("Commands:");
    puts("  help             this message");
    puts("  echo TEXT        print text");
    puts("  pid              current process id");
    puts("  ppid             parent process id");
    puts("  ls [PATH]        list directory");
    puts("  cat PATH...      print files");
    puts("  write PATH TEXT  overwrite file with TEXT");
    puts("  append PATH TEXT append TEXT to file");
    puts("  cp SRC DST       copy file");
    puts("  mv SRC DST       move file");
    puts("  mkdir PATH       create directory");
    puts("  touch PATH       create empty file");
    puts("  rm PATH...       remove files");
    puts("  ps               list processes");
    puts("  clear            clear the screen");
    puts("  run PATH [ARGS]  run an ELF program and wait");
    puts("  runbg PATH [ARGS] run an ELF program in background");
    puts("  wait PID         wait for a child process");
    puts("  exit             leave the user shell");
}

static int split_line(char *line, char **argv, int capacity) {
    int argc = 0;
    char *cursor = line;

    while (argc < capacity - 1) {
        while (*cursor == ' ') {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }

        argv[argc++] = cursor;
        while (*cursor != '\0' && *cursor != ' ') {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        *cursor++ = '\0';
    }

    argv[argc] = NULL;
    return argc;
}

static int parse_int(const char *text) {
    int value = 0;
    if (text == NULL || *text == '\0') {
        return -1;
    }
    for (const char *cursor = text; *cursor != '\0'; cursor++) {
        if (*cursor < '0' || *cursor > '9') {
            return -1;
        }
        value = value * 10 + (*cursor - '0');
    }
    return value;
}

static int run_process(const char *path, char **arguments, int wait) {
    long pid = sys_fork();
    if (pid < 0) {
        return -1;
    }
    if (pid == 0) {
        sys_exec(path, arguments);
        out("sh: exec failed: ");
        puts(path);
        sys_exit(127);
    }

    if (!wait) {
        return (int)pid;
    }

    int status = 0;
    if (sys_waitpid((int)pid, &status, 0) < 0) {
        return -1;
    }
    return status;
}

static void reap_background(void) {
    int status = 0;
    while (sys_waitpid(-1, &status, TINKER_WAIT_NOHANG) > 0) {
    }
}

static void execute_command(int argc, char **argv) {
    if (argc == 0) {
        return;
    }

    const char *command = argv[0];
    if (strcmp(command, "help") == 0) {
        command_help();
        return;
    }
    if (strcmp(command, "exit") == 0) {
        sys_exit(0);
    }
    if (strcmp(command, "run") == 0) {
        if (argc < 2) {
            puts("usage: run PATH [ARGS]");
        } else if (run_process(argv[1], &argv[1], 1) < 0) {
            puts("run: failed");
        }
        return;
    }
    if (strcmp(command, "runbg") == 0) {
        if (argc < 2) {
            puts("usage: runbg PATH [ARGS]");
            return;
        }
        int pid = run_process(argv[1], &argv[1], 0);
        if (pid < 0) {
            puts("runbg: failed");
        } else {
            out("runbg: pid ");
            print_uint((uint64_t)pid);
            putchar('\n');
        }
        return;
    }
    if (strcmp(command, "wait") == 0) {
        int pid = argc > 1 ? parse_int(argv[1]) : -1;
        if (pid < 0) {
            puts("usage: wait PID");
            return;
        }
        int status = 0;
        if (sys_waitpid(pid, &status, 0) < 0) {
            puts("wait: no such child");
        } else {
            print_uint((uint64_t)status);
            putchar('\n');
        }
        return;
    }

    if (run_process("/bin/core", argv, 1) < 0) {
        out("sh: command not found: ");
        puts(command);
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    puts("TinkerOS user shell");
    puts("Type 'help' for commands.");

    char line[LINE_SIZE];
    char *arguments[ARG_MAX];
    for (;;) {
        reap_background();
        const char *prompt = "tinker@tinkeros:~$ ";
        sys_write(1, prompt, strlen(prompt));
        if (read_line(line, sizeof(line)) < 0) {
            sys_exit(1);
        }
        int count = split_line(line, arguments, ARG_MAX);
        execute_command(count, arguments);
    }
}
