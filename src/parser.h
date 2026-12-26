#ifndef PARSER_H
#define PARSER_H

#include "lexer.h"
#include "shell.h"

typedef struct {
    CmdGroup *groups;
    size_t ngroups;
} CmdList;

typedef enum { PARSE_OK, PARSE_SYNTAX, PARSE_NOMEM } ParseResult;

ParseResult parse_tokens(const TokenList *tokens, CmdList *out);
void cmdlist_free(CmdList *list);

#endif
