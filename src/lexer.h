#ifndef LEXER_H
#define LEXER_H

#include <stddef.h>

typedef enum {
    TOK_NAME,
    TOK_PIPE,
    TOK_AMP,
    TOK_SEMI,
    TOK_IN,
    TOK_OUT,
    TOK_APPEND,
    TOK_END
} TokenType;

typedef struct {
    TokenType type;
    char *text;
} Token;

typedef struct {
    Token *items;
    size_t count;
    size_t cap;
} TokenList;

int lex(const char *line, TokenList *out);
void tokens_free(TokenList *list);

#endif
