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
    int32_t arg;
    int16_t off;
    uint8_t val;
    uint8_t _pad;
} VMOp;

/* fused pairs: slot i runs ops i and i+1. Slot i+1 keeps its own handler
 * so jumps landing on it still work. */
enum { F_ADD_JNZ, F_SET_JNZ, F_MUL_SET, F_MUL_MUL, F_SET_ADD, F_ADD_ADD, F_SET_SET, F_SET_MUL, F_N };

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
    static const void *const fused[F_N] = {
        [F_ADD_JNZ] = &&f_add_jnz, [F_SET_JNZ] = &&f_set_jnz, [F_MUL_SET] = &&f_mul_set,
        [F_MUL_MUL] = &&f_mul_mul, [F_SET_ADD] = &&f_set_add, [F_ADD_ADD] = &&f_add_add,
        [F_SET_SET] = &&f_set_set, [F_SET_MUL] = &&f_set_mul,
    };
    for (size_t i = 0; i < n; i++) {
        prog[i] = (VMOp){ .h = labels[tk[i].op], .arg = tk[i].arg, .off = tk[i].off, .val = tk[i].val };
        if (i + 1 >= n)
            continue;
        int a = tk[i].op, b = tk[i + 1].op, f = -1;
        if (a == OP_ADD && b == OP_JNZ) f = F_ADD_JNZ;
        else if (a == OP_SET && b == OP_JNZ) f = F_SET_JNZ;
        else if (a == OP_MUL && b == OP_SET) f = F_MUL_SET;
        else if (a == OP_MUL && b == OP_MUL) f = F_MUL_MUL;
        else if (a == OP_SET && b == OP_ADD) f = F_SET_ADD;
        else if (a == OP_ADD && b == OP_ADD) f = F_ADD_ADD;
        else if (a == OP_SET && b == OP_SET) f = F_SET_SET;
        else if (a == OP_SET && b == OP_MUL) f = F_SET_MUL;
        if (f >= 0)
            prog[i].h = fused[f];
    }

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
#define SKIP2() do { ip += 2; goto *ip->h; } while (0)
f_add_jnz:
    dp[ip->off] += ip->val;
    ip++;
    goto do_jnz;
f_set_jnz:
    dp[ip->off] = ip->val;
    ip++;
    goto do_jnz;
f_mul_set:
    dp[ip->off] += dp[ip->arg] * ip->val;
    dp[ip[1].off] = ip[1].val;
    SKIP2();
f_mul_mul:
    dp[ip->off] += dp[ip->arg] * ip->val;
    dp[ip[1].off] += dp[ip[1].arg] * ip[1].val;
    SKIP2();
f_set_add:
    dp[ip->off] = ip->val;
    dp[ip[1].off] += ip[1].val;
    SKIP2();
f_add_add:
    dp[ip->off] += ip->val;
    dp[ip[1].off] += ip[1].val;
    SKIP2();
f_set_set:
    dp[ip->off] = ip->val;
    dp[ip[1].off] = ip[1].val;
    SKIP2();
f_set_mul:
    dp[ip->off] = ip->val;
    dp[ip[1].off] += dp[ip[1].arg] * ip[1].val;
    SKIP2();
do_end:
    fflush(stdout);
    free(prog);
    bf_tape_free(tape);
    return 0;
#undef NEXT
}
