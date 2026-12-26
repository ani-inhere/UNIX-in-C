#define _POSIX_C_SOURCE 200809L

#include "prompt.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char *get_cwd_dup(void)
{
    size_t size = 256;

    for (;;) {
        char *buf = malloc(size);
        if (!buf)
            return NULL;
        if (getcwd(buf, size))
            return buf;
        free(buf);
        if (errno != ERANGE)
            return NULL;
        size *= 2;
    }
}

void print_prompt(const ShellState *st)
{
    struct passwd *pw = getpwuid(getuid());
    const char *user = pw ? pw->pw_name : "user";
    char host[256];
    char *cwd = get_cwd_dup();
    size_t home_len = strlen(st->home_dir);

    if (gethostname(host, sizeof host) != 0)
        strcpy(host, "localhost");
    host[sizeof host - 1] = '\0';

    if (cwd && strncmp(cwd, st->home_dir, home_len) == 0 &&
        (cwd[home_len] == '\0' || cwd[home_len] == '/'))
        printf("<%s@%s:~%s> ", user, host, cwd + home_len);
    else
        printf("<%s@%s:%s> ", user, host, cwd ? cwd : "?");

    fflush(stdout);
    free(cwd);
}
