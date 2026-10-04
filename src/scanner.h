#ifndef BFI_SCANNER_H
#define BFI_SCANNER_H

#include <stddef.h> /* For size_t */
#include <stdint.h>

/* Optimized IR. `dp` is the data pointer, `off` is relative to it.
 * Ops are dense so dispatch tables stay small. */
enum BF_OP {
    OP_END = 0, /* stop */
    OP_ADD,     /* dp[off] += val */
    OP_SET,     /* dp[off] = val */
    OP_MUL,     /* dp[off] += dp[arg] * val */
    OP_MOVE,    /* dp += arg */
    OP_OUT,     /* output dp[off], arg times */
    OP_IN,      /* dp[off] = input, arg times */
    OP_JZ,      /* dp += off; if (!*dp) goto arg (one past matching OP_JNZ) */
    OP_JNZ,     /* dp += off; if (*dp) goto arg (one past matching OP_JZ) */
    OP_SCAN,    /* dp += off; while (*dp) dp += arg */
    OP_COUNT
};

typedef struct __bf_token {
    uint8_t op;
    uint8_t val;
    int16_t off;
    int32_t arg;
} BF_Token;

/* a dynamic array of tokens */
typedef struct __bf_tokenlist {
    BF_Token *tokens;
    unsigned int len;
    unsigned int cap;
} BF_TokenList;

#endif /* BFI_SCANNER_H */
