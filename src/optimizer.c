#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "scanner.h"
#include "optimizer.h"

#define MAX_LOOP_OFFSETS 128

typedef struct {
    int offset;
    int delta;
} OffsetDelta;

static BF_TokenList *tokenlist_alloc(unsigned int cap) {
    BF_TokenList *tl = malloc(sizeof(*tl));
    assert(tl != NULL);
    tl->len = 0;
    tl->cap = cap > 16 ? cap : 16;
    tl->tokens = malloc(sizeof(*tl->tokens) * tl->cap);
    assert(tl->tokens != NULL);
    return tl;
}

static void tokenlist_free(BF_TokenList *tl) {
    if (tl) {
        if (tl->tokens)
            free(tl->tokens);
        free(tl);
    }
}

static void tokenlist_append(BF_TokenList *tl, const BF_Token *t) {
    if (tl->len == tl->cap) {
        tl->cap <<= 1;
        tl->tokens = realloc(tl->tokens, sizeof(*tl->tokens) * tl->cap);
        assert(tl->tokens != NULL);
    }
    tl->tokens[tl->len++] = *t;
}

static void relink_jumps(BF_TokenList *tl) {
    if (tl->len == 0)
        return;

    unsigned int *stack = malloc(sizeof(unsigned int) * tl->len);
    assert(stack != NULL);
    unsigned int top = 0;

    for (unsigned int i = 0; i < tl->len; i++) {
        if (tl->tokens[i].op == '[') {
            stack[top++] = i;
        } else if (tl->tokens[i].op == ']') {
            if (top > 0) {
                unsigned int j = stack[--top];
                tl->tokens[j].data = i;
                tl->tokens[i].data = j;
            }
        }
    }
    free(stack);
}

/* Pass 1: Combine consecutive +/- and >/< */
static BF_TokenList *pass_cancel_merge(BF_TokenList *in) {
    BF_TokenList *out = tokenlist_alloc(in->len);
    unsigned int i = 0;

    while (i < in->len) {
        int op = in->tokens[i].op;

        if (op == CMD_EXIT) {
            i++;
            continue;
        }

        if (op == '>' || op == '<') {
            int shift = 0;
            while (i < in->len && (in->tokens[i].op == '>' || in->tokens[i].op == '<')) {
                shift += (in->tokens[i].op == '>') ? in->tokens[i].data : -in->tokens[i].data;
                i++;
            }
            if (shift > 0) {
                BF_Token t = { .op = '>', .data = shift, .offset = 0 };
                tokenlist_append(out, &t);
            } else if (shift < 0) {
                BF_Token t = { .op = '<', .data = -shift, .offset = 0 };
                tokenlist_append(out, &t);
            }
            continue;
        }

        if (op == '+' || op == '-') {
            int off = in->tokens[i].offset;
            int val = 0;
            while (i < in->len && (in->tokens[i].op == '+' || in->tokens[i].op == '-')
                   && in->tokens[i].offset == off) {
                int delta = (in->tokens[i].op == '+') ? in->tokens[i].data : -in->tokens[i].data;
                val = (val + delta) % 256;
                i++;
            }
            val = (val % 256 + 256) % 256;
            if (val > 128) {
                BF_Token t = { .op = '-', .data = 256 - val, .offset = off };
                tokenlist_append(out, &t);
            } else if (val > 0) {
                BF_Token t = { .op = '+', .data = val, .offset = off };
                tokenlist_append(out, &t);
            }
            continue;
        }

        tokenlist_append(out, &in->tokens[i]);
        i++;
    }

    relink_jumps(out);
    return out;
}

/* Check if loop is a linear multiply/move loop:
 * - only +, -, >, <
 * - net pointer shift is 0
 * - net delta at offset 0 is -1
 */
static int analyze_linear_loop(BF_TokenList *tl, unsigned int start, unsigned int end,
                               OffsetDelta *deltas, int *num_deltas) {
    int ptr = 0;
    *num_deltas = 0;

    for (unsigned int k = start + 1; k < end; k++) {
        int op = tl->tokens[k].op;
        int data = tl->tokens[k].data;

        if (op == '>') {
            ptr += data;
        } else if (op == '<') {
            ptr -= data;
        } else if (op == '+' || op == '-') {
            int d = (op == '+') ? data : -data;
            int found = 0;
            for (int j = 0; j < *num_deltas; j++) {
                if (deltas[j].offset == ptr) {
                    deltas[j].delta += d;
                    found = 1;
                    break;
                }
            }
            if (!found) {
                if (*num_deltas >= MAX_LOOP_OFFSETS)
                    return 0;
                deltas[*num_deltas].offset = ptr;
                deltas[*num_deltas].delta = d;
                (*num_deltas)++;
            }
        } else {
            /* Any other op (nested loop, I/O) means not a linear loop */
            return 0;
        }
    }

    if (ptr != 0)
        return 0;

    /* Loop counter at offset 0 must have delta == -1 */
    int c0_delta = 0;
    for (int j = 0; j < *num_deltas; j++) {
        if (deltas[j].offset == 0) {
            c0_delta = deltas[j].delta;
            break;
        }
    }

    /* Modulo 256 check: delta of -1 or 255 */
    if ((c0_delta % 256 + 256) % 256 != 255)
        return 0;

    return 1;
}

/* Pass 2: Idiom recognition (clear, scan, linear move/mul) and dead loops */
static BF_TokenList *pass_idioms(BF_TokenList *in) {
    BF_TokenList *out = tokenlist_alloc(in->len);
    unsigned int i = 0;

    while (i < in->len) {
        BF_Token t = in->tokens[i];

        if (t.op == '[') {
            unsigned int match = (unsigned int)t.data;
            unsigned int loop_len = match - i - 1;

            /* Check dead loop: if previous token was CMD_CLEAR or another ']' with no movement */
            if (out->len > 0) {
                int prev_op = out->tokens[out->len - 1].op;
                if (prev_op == CMD_CLEAR) {
                    /* Cell is zero, skip loop entirely */
                    i = match + 1;
                    continue;
                }
            } else {
                /* Program start: tape is zero, skip initial loop */
                i = match + 1;
                continue;
            }

            /* Clear loop: [-] or [+] */
            if (loop_len == 1) {
                BF_Token inner = in->tokens[i + 1];
                if ((inner.op == '-' || inner.op == '+') && (inner.data % 2 != 0)) {
                    BF_Token clear_tok = { .op = CMD_CLEAR, .data = 0, .offset = 0 };
                    tokenlist_append(out, &clear_tok);
                    i = match + 1;
                    continue;
                }
                if (inner.op == '>') {
                    BF_Token scan_tok = { .op = CMD_SCAN_FWD, .data = inner.data, .offset = 0 };
                    tokenlist_append(out, &scan_tok);
                    i = match + 1;
                    continue;
                }
                if (inner.op == '<') {
                    BF_Token scan_tok = { .op = CMD_SCAN_BACK, .data = inner.data, .offset = 0 };
                    tokenlist_append(out, &scan_tok);
                    i = match + 1;
                    continue;
                }
            }

            /* Linear multiply/move loop */
            OffsetDelta deltas[MAX_LOOP_OFFSETS];
            int num_deltas = 0;
            if (analyze_linear_loop(in, i, match, deltas, &num_deltas)) {
                for (int j = 0; j < num_deltas; j++) {
                    if (deltas[j].offset != 0 && deltas[j].delta != 0) {
                        BF_Token mul_tok = {
                            .op = CMD_ADD_MUL,
                            .data = deltas[j].delta,
                            .offset = deltas[j].offset
                        };
                        tokenlist_append(out, &mul_tok);
                    }
                }
                BF_Token clear_tok = { .op = CMD_CLEAR, .data = 0, .offset = 0 };
                tokenlist_append(out, &clear_tok);
                i = match + 1;
                continue;
            }
        }

        tokenlist_append(out, &t);
        i++;
    }

    relink_jumps(out);
    return out;
}

/* Pass 3: Constant folding: CMD_CLEAR + (+) -> CMD_SET */
static BF_TokenList *pass_fold_constants(BF_TokenList *in) {
    BF_TokenList *out = tokenlist_alloc(in->len);
    unsigned int i = 0;

    while (i < in->len) {
        BF_Token t = in->tokens[i];

        if (t.op == CMD_CLEAR && (i + 1 < in->len)) {
            BF_Token next = in->tokens[i + 1];
            if (next.offset == t.offset) {
                if (next.op == '+') {
                    BF_Token set_tok = { .op = CMD_SET, .data = (next.data % 256), .offset = t.offset };
                    tokenlist_append(out, &set_tok);
                    i += 2;
                    continue;
                } else if (next.op == '-') {
                    int val = (256 - (next.data % 256)) % 256;
                    BF_Token set_tok = { .op = CMD_SET, .data = val, .offset = t.offset };
                    tokenlist_append(out, &set_tok);
                    i += 2;
                    continue;
                } else if (next.op == CMD_CLEAR) {
                    /* Redundant clear */
                    i++;
                    continue;
                }
            }
        }

        tokenlist_append(out, &t);
        i++;
    }

    relink_jumps(out);
    return out;
}

/* Pass 4: Balanced shift folding: > N ... < N (or < N ... > N) around simple operations */
static BF_TokenList *pass_fold_balanced_shifts(BF_TokenList *in) {
    BF_TokenList *out = tokenlist_alloc(in->len);
    unsigned int i = 0;

    while (i < in->len) {
        BF_Token t = in->tokens[i];

        if ((t.op == '>' || t.op == '<') && (i + 2 < in->len)) {
            int opposite = (t.op == '>') ? '<' : '>';
            int shift = (t.op == '>') ? t.data : -t.data;
            unsigned int k = i + 1;
            int valid = 1;

            while (k < in->len) {
                int op = in->tokens[k].op;
                if (op == opposite && in->tokens[k].data == t.data) {
                    /* Found matching opposite shift */
                    break;
                }
                if (op != '+' && op != '-' && op != CMD_CLEAR && op != CMD_SET) {
                    valid = 0;
                    break;
                }
                k++;
            }

            if (valid && k < in->len && k > i + 1) {
                /* Balanced shift found: emit inner tokens with adjusted offset */
                for (unsigned int m = i + 1; m < k; m++) {
                    BF_Token inner = in->tokens[m];
                    inner.offset += shift;
                    tokenlist_append(out, &inner);
                }
                i = k + 1;
                continue;
            }
        }

        tokenlist_append(out, &t);
        i++;
    }

    relink_jumps(out);
    return out;
}

BF_TokenList *bf_optimize(BF_TokenList *tl) {
    if (!tl || tl->len == 0)
        return tl;

    BF_TokenList *curr = tl;

    /* Multi-pass pipeline */
    for (int iter = 0; iter < 2; iter++) {
        BF_TokenList *p1 = pass_cancel_merge(curr);
        if (curr != tl)
            tokenlist_free(curr);

        BF_TokenList *p2 = pass_idioms(p1);
        tokenlist_free(p1);

        BF_TokenList *p3 = pass_fold_constants(p2);
        tokenlist_free(p2);

        BF_TokenList *p4 = pass_fold_balanced_shifts(p3);
        tokenlist_free(p3);

        curr = p4;
    }

    /* Final pass: ensure CMD_EXIT is present */
    BF_Token exit_tok = { .op = CMD_EXIT, .data = 0, .offset = 0 };
    tokenlist_append(curr, &exit_tok);
    relink_jumps(curr);

    return curr;
}
