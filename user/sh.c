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
        } else if (sys_spawn(argv[1], &argv[1], 1) < 0) {
            puts("run: failed");
        }
        return;
    }
    if (strcmp(command, "runbg") == 0) {
        if (argc < 2) {
            puts("usage: runbg PATH [ARGS]");
        } else if (sys_spawn(argv[1], &argv[1], 0) < 0) {
            puts("runbg: failed");
        }
        return;
    }

    if (sys_spawn("/bin/core", argv, 1) < 0) {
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
        const char *prompt = "tinker@tinkeros:~$ ";
        sys_write(1, prompt, strlen(prompt));
        if (read_line(line, sizeof(line)) < 0) {
            sys_exit(1);
        }
        int count = split_line(line, arguments, ARG_MAX);
        execute_command(count, arguments);
    }
}
