#include "libc.h"

#define LINE_SIZE 256
#define ARG_MAX 16
#define MAX_TOKENS 32
#define MAX_SEGMENTS 4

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
    puts("  cat [PATH...]    print files, or stdin without arguments");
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
    puts("Pipelines: cmd1 ARGS | cmd2 ARGS | cmd3 ARGS");
    puts("Redirection: cmd > FILE, cmd >> FILE, cmd < FILE");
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

static int split_pipeline(char *line, char **segments, int capacity) {
    int count = 0;
    char *start = line;
    char *cursor = line;

    for (;;) {
        if (*cursor == '|' || *cursor == '\0') {
            int saved = *cursor;
            *cursor = '\0';

            char *s = start;
            while (*s == ' ') {
                s++;
            }
            char *end = s + strlen(s);
            while (end > s && end[-1] == ' ') {
                *--end = '\0';
            }
            if (*s != '\0' && count < capacity) {
                segments[count++] = s;
            }

            if (saved == '\0') {
                break;
            }
            start = cursor + 1;
        }
        cursor++;
    }
    return count;
}

static void expand_operators(const char *input, char *output, size_t capacity) {
    size_t out = 0;
    for (size_t i = 0; input[i] != '\0' && out + 4 < capacity; i++) {
        char c = input[i];
        if (c == '<' || c == '>') {
            output[out++] = ' ';
            output[out++] = c;
            output[out++] = ' ';
        } else {
            output[out++] = c;
        }
    }
    output[out] = '\0';
}

static int tokenize(char *line, char **tokens, int capacity) {
    int count = 0;
    char *cursor = line;

    while (*cursor != '\0' && count < capacity - 1) {
        while (*cursor == ' ') {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        tokens[count++] = cursor;
        while (*cursor != '\0' && *cursor != ' ') {
            cursor++;
        }
        if (*cursor != '\0') {
            *cursor++ = '\0';
        }
    }

    tokens[count] = NULL;
    return count;
}

static char segment_buffer[LINE_SIZE];

static int parse_segment(char *text, char **argv, int argcap,
                         const char **in_path, const char **out_path,
                         int *out_append) {
    expand_operators(text, segment_buffer, sizeof(segment_buffer));

    char *tokens[MAX_TOKENS];
    int token_count = tokenize(segment_buffer, tokens, MAX_TOKENS);

    int argc = 0;
    *in_path = NULL;
    *out_path = NULL;
    *out_append = 0;

    for (int i = 0; i < token_count; i++) {
        if (strcmp(tokens[i], ">") == 0) {
            i++;
            if (i >= token_count) {
                return -1;
            }
            *out_append = 0;
            if (strcmp(tokens[i], ">") == 0) {
                *out_append = 1;
                i++;
                if (i >= token_count) {
                    return -1;
                }
            }
            *out_path = tokens[i];
        } else if (strcmp(tokens[i], "<") == 0) {
            i++;
            if (i >= token_count) {
                return -1;
            }
            *in_path = tokens[i];
        } else {
            if (argc >= argcap - 1) {
                return -1;
            }
            argv[argc++] = tokens[i];
        }
    }

    argv[argc] = NULL;
    return argc;
}

static void command_path(const char *command, char *buffer, size_t size) {
    if (command[0] == '/') {
        size_t i = 0;
        while (i + 1 < size && command[i] != '\0') { buffer[i] = command[i]; i++; }
        buffer[i] = '\0';
        return;
    }
    const char *prefix = "/bin/";
    size_t o = 0;
    while (o + 1 < size && prefix[o] != '\0') { buffer[o] = prefix[o]; o++; }
    size_t i = 0;
    while (o + 1 < size && command[i] != '\0') { buffer[o++] = command[i++]; }
    buffer[o] = '\0';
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

static void run_segment_child(char **argv, const char *in_path,
                              const char *out_path, int out_append) {
    if (in_path != NULL) {
        long fd = sys_open(in_path, TINKER_OPEN_READ);
        if (fd < 0) {
            out("sh: cannot open ");
            puts(in_path);
            sys_exit(1);
        }
        if (sys_dup2((int)fd, 0) < 0) {
            sys_exit(1);
        }
        sys_close((int)fd);
    }

    if (out_path != NULL) {
        int flags = TINKER_OPEN_WRITE | TINKER_OPEN_CREATE;
        flags |= out_append ? TINKER_OPEN_APPEND : TINKER_OPEN_TRUNC;
        long fd = sys_open(out_path, flags);
        if (fd < 0) {
            out("sh: cannot create ");
            puts(out_path);
            sys_exit(1);
        }
        if (sys_dup2((int)fd, 1) < 0) {
            sys_exit(1);
        }
        sys_close((int)fd);
    }

    if (argv[0] != NULL && strcmp(argv[0], "run") == 0 && argv[1] != NULL) {
        sys_exec(argv[1], &argv[1]);
    } else {
        char command_binary[64];
        command_path(argv[0] != NULL ? argv[0] : "", command_binary,
                     sizeof(command_binary));
        sys_exec(command_binary, argv);
    }

    out("sh: exec failed: ");
    puts(argv[0] != NULL ? argv[0] : "?");
    sys_exit(127);
}

static int run_pipeline(char **segments, int count) {
    int previous_read = -1;
    int pids[MAX_SEGMENTS];
    int npids = 0;
    int failed = 0;

    for (int i = 0; i < count; i++) {
        char *argv[MAX_TOKENS];
        const char *in_path;
        const char *out_path;
        int out_append;
        int argc = parse_segment(segments[i], argv, MAX_TOKENS,
                                 &in_path, &out_path, &out_append);
        if (argc <= 0) {
            out("sh: syntax error near `");
            puts(segments[i]);
            out("'\n");
            failed = 1;
            break;
        }

        int pipefd[2] = {-1, -1};
        if (i + 1 < count && sys_pipe(pipefd) < 0) {
            out("sh: pipe failed\n");
            failed = 1;
            break;
        }

        long pid = sys_fork();
        if (pid < 0) {
            out("sh: fork failed\n");
            if (pipefd[0] >= 0) {
                sys_close(pipefd[0]);
                sys_close(pipefd[1]);
            }
            failed = 1;
            break;
        }

        if (pid == 0) {
            if (previous_read >= 0) {
                if (sys_dup2(previous_read, 0) < 0) {
                    sys_exit(1);
                }
                sys_close(previous_read);
            }
            if (i + 1 < count) {
                if (sys_dup2(pipefd[1], 1) < 0) {
                    sys_exit(1);
                }
                sys_close(pipefd[1]);
                sys_close(pipefd[0]);
            }
            run_segment_child(argv, in_path, out_path, out_append);
        }

        if (npids < MAX_SEGMENTS) {
            pids[npids++] = (int)pid;
        }

        if (previous_read >= 0) {
            sys_close(previous_read);
        }
        if (i + 1 < count) {
            sys_close(pipefd[1]);
            previous_read = pipefd[0];
        } else {
            previous_read = -1;
        }
    }

    if (previous_read >= 0) {
        sys_close(previous_read);
    }

    int status = failed ? 1 : 0;
    for (int i = 0; i < npids; i++) {
        int child_status = 0;
        if (sys_waitpid(pids[i], &child_status, 0) > 0) {
            if (child_status != 0) {
                status = child_status;
            }
        }
    }
    return status;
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

    char command_binary[64];
    command_path(command, command_binary, sizeof(command_binary));
    if (run_process(command_binary, argv, 1) < 0) {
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
    char *segments[MAX_SEGMENTS];
    for (;;) {
        reap_background();
        const char *prompt = "tinker@tinkeros:~$ ";
        sys_write(1, prompt, strlen(prompt));
        if (read_line(line, sizeof(line)) < 0) {
            sys_exit(1);
        }

        int count = split_pipeline(line, segments, MAX_SEGMENTS);
        if (count == 0) {
            continue;
        }

        if (count == 1) {
            char *command_argv[MAX_TOKENS];
            const char *in_path;
            const char *out_path;
            int out_append;
            int command_argc = parse_segment(segments[0], command_argv,
                                             MAX_TOKENS, &in_path,
                                             &out_path, &out_append);
            if (command_argc <= 0) {
                continue;
            }
            if (in_path == NULL && out_path == NULL) {
                execute_command(command_argc, command_argv);
                continue;
            }
        }

        run_pipeline(segments, count);
    }
}
