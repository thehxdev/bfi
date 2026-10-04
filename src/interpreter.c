#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* BFI */
#include "scanner.h"
#include "interpreter.h"

/* ponytail: fixed tape with a guard margin on the left for programs that
 * dip below cell 0 briefly; no bounds checks. */
#define TAPE_LEFT  (1 << 16)
#define TAPE_RIGHT (1 << 22)

unsigned char *bf_tape_alloc(void) {
    unsigned char *t = calloc(TAPE_LEFT + TAPE_RIGHT, 1);
    return t ? t + TAPE_LEFT : NULL;
}

void bf_tape_free(unsigned char *t) {
    free(t - TAPE_LEFT);
}

/* Direct-threaded interpreter: each token's op is replaced by the label
 * address of its handler, so dispatch is one indirect jump. */
typedef struct {
    const void *h;
    int32_t off;
    int32_t arg;
    uint8_t val;
} VMOp;

int bf_execute(const BF_Token *tk) {
    static const void *const labels[OP_COUNT] = {
        [OP_END] = &&do_end, [OP_ADD] = &&do_add, [OP_SET] = &&do_set,
        [OP_MUL] = &&do_mul, [OP_MOVE] = &&do_move, [OP_OUT] = &&do_out,
        [OP_IN] = &&do_in, [OP_JZ] = &&do_jz, [OP_JNZ] = &&do_jnz,
        [OP_SCAN] = &&do_scan,
    };
    size_t n = 0;
    while (tk[n].op != OP_END)
        n++;
    n++;

    VMOp *prog = malloc(n * sizeof(*prog));
    unsigned char *tape = bf_tape_alloc();
    if (!prog || !tape) {
        free(prog);
        return 1;
    }
    for (size_t i = 0; i < n; i++)
        prog[i] = (VMOp){ labels[tk[i].op], tk[i].off, tk[i].arg, tk[i].val };

    const VMOp *ip = prog;
    unsigned char *dp = tape;
#define NEXT() goto *(++ip)->h
    goto *ip->h;

do_add:
    dp[ip->off] += ip->val;
    NEXT();
do_set:
    dp[ip->off] = ip->val;
    NEXT();
do_mul:
    dp[ip->off] += dp[ip->arg] * ip->val;
    NEXT();
do_move:
    dp += ip->arg;
    NEXT();
do_out:
    for (int i = 0; i < ip->arg; i++)
        putchar(dp[ip->off]);
    NEXT();
do_in:
    for (int i = 0; i < ip->arg; i++)
        dp[ip->off] = getchar();
    NEXT();
do_jz:
    dp += ip->off;
    if (!*dp) {
        ip = prog + ip->arg;
        goto *ip->h;
    }
    NEXT();
do_jnz:
    dp += ip->off;
    if (*dp) {
        ip = prog + ip->arg;
        goto *ip->h;
    }
    NEXT();
do_scan:
    dp += ip->off;
    if (ip->arg == 1) {
        dp = memchr(dp, 0, (size_t)(tape + TAPE_RIGHT - dp));
    } else if (ip->arg == -1) {
        while (*dp)
            dp--;
    } else {
        while (*dp)
            dp += ip->arg;
    }
    NEXT();
do_end:
    fflush(stdout);
    free(prog);
    bf_tape_free(tape);
    return 0;
#undef NEXT
}
