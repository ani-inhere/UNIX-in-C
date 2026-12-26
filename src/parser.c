#define _POSIX_C_SOURCE 200809L

#include "parser.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const Token *tok;
} Parser;

static int add_arg(AtomicCmd *cmd, const char *text)
{
    char **argv = realloc(cmd->argv, (cmd->argc + 2) * sizeof *argv);

    if (!argv)
        return -1;
    cmd->argv = argv;
    argv[cmd->argc] = strdup(text);
    if (!argv[cmd->argc])
        return -1;
    argv[++cmd->argc] = NULL;
    return 0;
}

static int add_redir(AtomicCmd *cmd, RedirType type, const char *path)
{
    Redir *redirs = realloc(cmd->redirs, (cmd->nredirs + 1) * sizeof *redirs);

    if (!redirs)
        return -1;
    cmd->redirs = redirs;
    redirs[cmd->nredirs].type = type;
    redirs[cmd->nredirs].path = strdup(path);
    if (!redirs[cmd->nredirs].path)
        return -1;
    cmd->nredirs++;
    return 0;
}

static ParseResult parse_atomic(Parser *p, AtomicCmd *cmd)
{
    if (p->tok->type != TOK_NAME)
        return PARSE_SYNTAX;
    if (add_arg(cmd, p->tok->text) != 0)
        return PARSE_NOMEM;
    p->tok++;

    for (;;) {
        RedirType type;

        switch (p->tok->type) {
        case TOK_NAME:
            if (add_arg(cmd, p->tok->text) != 0)
                return PARSE_NOMEM;
            p->tok++;
            continue;
        case TOK_IN:     type = REDIR_IN;     break;
        case TOK_OUT:    type = REDIR_OUT;    break;
        case TOK_APPEND: type = REDIR_APPEND; break;
        default:
            return PARSE_OK;
        }

        p->tok++;
        if (p->tok->type != TOK_NAME)
            return PARSE_SYNTAX;
        if (add_redir(cmd, type, p->tok->text) != 0)
            return PARSE_NOMEM;
        p->tok++;
    }
}

static ParseResult parse_cmd_group(Parser *p, CmdGroup *group)
{
    for (;;) {
        ParseResult res;
        AtomicCmd *atoms = realloc(group->atoms,
                                   (group->natoms + 1) * sizeof *atoms);
        if (!atoms)
            return PARSE_NOMEM;
        group->atoms = atoms;
        memset(&atoms[group->natoms], 0, sizeof *atoms);
        group->natoms++;

        res = parse_atomic(p, &atoms[group->natoms - 1]);
        if (res != PARSE_OK || p->tok->type != TOK_PIPE)
            return res;
        p->tok++;
    }
}

static ParseResult parse_shell_cmd(Parser *p, CmdList *list)
{
    for (;;) {
        ParseResult res;
        CmdGroup *group;
        CmdGroup *groups = realloc(list->groups,
                                   (list->ngroups + 1) * sizeof *groups);
        if (!groups)
            return PARSE_NOMEM;
        list->groups = groups;
        group = &groups[list->ngroups++];
        memset(group, 0, sizeof *group);

        res = parse_cmd_group(p, group);
        if (res != PARSE_OK)
            return res;
        group->cmd_name = strdup(group->atoms[0].argv[0]);
        if (!group->cmd_name)
            return PARSE_NOMEM;

        if (p->tok->type == TOK_AMP) {
            group->is_bg = 1;
            p->tok++;
            if (p->tok->type == TOK_END)
                return PARSE_OK;
        } else if (p->tok->type == TOK_SEMI) {
            p->tok++;
        } else {
            return p->tok->type == TOK_END ? PARSE_OK : PARSE_SYNTAX;
        }
    }
}

ParseResult parse_tokens(const TokenList *tokens, CmdList *out)
{
    Parser p;
    ParseResult res;

    out->groups = NULL;
    out->ngroups = 0;
    p.tok = tokens->items;

    res = parse_shell_cmd(&p, out);
    if (res != PARSE_OK)
        cmdlist_free(out);
    return res;
}

void cmdlist_free(CmdList *list)
{
    size_t g, a, i;

    for (g = 0; g < list->ngroups; g++) {
        CmdGroup *group = &list->groups[g];

        for (a = 0; a < group->natoms; a++) {
            AtomicCmd *cmd = &group->atoms[a];

            for (i = 0; i < cmd->argc; i++)
                free(cmd->argv[i]);
            for (i = 0; i < cmd->nredirs; i++)
                free(cmd->redirs[i].path);
            free(cmd->argv);
            free(cmd->redirs);
        }
        free(group->atoms);
        free(group->cmd_name);
    }
    free(list->groups);
    list->groups = NULL;
    list->ngroups = 0;
}
