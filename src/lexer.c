#define _POSIX_C_SOURCE 200809L

#include "lexer.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static int push_token(TokenList *list, TokenType type, char *text)
{
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 16;
        Token *items = realloc(list->items, cap * sizeof *items);
        if (!items)
            return -1;
        list->items = items;
        list->cap = cap;
    }
    list->items[list->count].type = type;
    list->items[list->count].text = text;
    list->count++;
    return 0;
}

static int is_operator(char c)
{
    return c == '|' || c == '&' || c == ';' || c == '<' || c == '>';
}

int lex(const char *line, TokenList *out)
{
    const char *p = line;

    out->items = NULL;
    out->count = 0;
    out->cap = 0;

    while (*p) {
        TokenType type;
        size_t width = 1;

        if (isspace((unsigned char)*p)) {
            p++;
            continue;
        }

        if (!is_operator(*p)) {
            const char *start = p;
            size_t len;
            char *text;

            while (*p && !isspace((unsigned char)*p) && !is_operator(*p))
                p++;
            len = (size_t)(p - start);
            text = malloc(len + 1);
            if (!text)
                goto fail;
            memcpy(text, start, len);
            text[len] = '\0';
            if (push_token(out, TOK_NAME, text) != 0) {
                free(text);
                goto fail;
            }
            continue;
        }

        switch (*p) {
        case '|': type = TOK_PIPE; break;
        case '&': type = TOK_AMP;  break;
        case ';': type = TOK_SEMI; break;
        case '<': type = TOK_IN;   break;
        default:
            if (p[1] == '>') {
                type = TOK_APPEND;
                width = 2;
            } else {
                type = TOK_OUT;
            }
            break;
        }
        if (push_token(out, type, NULL) != 0)
            goto fail;
        p += width;
    }

    if (push_token(out, TOK_END, NULL) != 0)
        goto fail;
    return 0;

fail:
    tokens_free(out);
    return -1;
}

void tokens_free(TokenList *list)
{
    size_t i;

    for (i = 0; i < list->count; i++)
        free(list->items[i].text);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}
