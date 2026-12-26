#define _POSIX_C_SOURCE 200809L

#include "builtins.h"
#include "exec.h"
#include "jobs.h"
#include "lexer.h"
#include "parser.h"
#include "prompt.h"
#include "shell.h"
#include "signals.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

static void process_line(ShellState *st, const char *line, int record)
{
    TokenList tokens;
    CmdList list;
    ParseResult res;

    if (lex(line, &tokens) != 0) {
        perror("lexer");
        return;
    }
    if (tokens.items[0].type == TOK_END) {
        tokens_free(&tokens);
        return;
    }

    res = parse_tokens(&tokens, &list);
    tokens_free(&tokens);
    if (res != PARSE_OK) {
        puts(res == PARSE_SYNTAX ? "Invalid Syntax!" : "Out of memory");
        return;
    }

    if (record)
        log_add(st, line, &list);
    execute_list(st, &list);
    cmdlist_free(&list);
}

static void exec_unlogged(ShellState *st, const char *line)
{
    process_line(st, line, 0);
}

int main(void)
{
    ShellState st;
    char *line = NULL;
    size_t cap = 0;

    memset(&st, 0, sizeof st);
    st.exec_line = exec_unlogged;
    st.home_dir = get_cwd_dup();
    if (!st.home_dir || log_init(&st) != 0 || signals_init() != 0) {
        perror("shell");
        log_free(&st);
        free(st.home_dir);
        return EXIT_FAILURE;
    }

    setvbuf(stdin, NULL, _IONBF, 0);

    for (;;) {
        jobs_reap(&st.jobs);
        print_prompt(&st);

        errno = 0;
        if (getline(&line, &cap, stdin) == -1) {
            if (errno == EINTR && !feof(stdin)) {
                clearerr(stdin);
                putchar('\n');
                continue;
            }
            break;
        }
        line[strcspn(line, "\n")] = '\0';
        process_line(&st, line, 1);
    }

    if (terminal_interactive())
        putchar('\n');
    signals_logout(&st.jobs);
    free(line);
    log_free(&st);
    free(st.prev_dir);
    free(st.home_dir);
    terminal_close();
    puts("logout");
    return EXIT_SUCCESS;
}
