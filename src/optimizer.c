#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "scanner.h"
#include "optimizer.h"

/* Abstract state of one cell, offset relative to the real data pointer.
 * known:  value is `val`; memory is stale if `dirty`.
 * !known: true value is memory + `val` (pending delta). */
typedef struct {
    int off;
    int known;
    uint8_t val;
    uint8_t dirty;
} Cell;

#define MAXC 256          /* tracked cells per block */
#define MAX_LIN 64        /* distinct cells in a linear loop */
#define MAX_POS 8192      /* rebase pointer beyond this (int16 offsets) */

typedef struct {
    BF_TokenList *out;
    Cell c[MAXC];
    int n;
    int all_zero;   /* untracked cells are known zero (program start) */
    int pos;        /* virtual pointer relative to real one */
} Opt;

static void emit(Opt *o, int op, int off, int val, int arg) {
    BF_TokenList *tl = o->out;
    if (tl->len == tl->cap) {
        tl->cap = tl->cap ? tl->cap * 2 : 1024;
        tl->tokens = realloc(tl->tokens, tl->cap * sizeof(*tl->tokens));
        assert(tl->tokens != NULL);
    }
    tl->tokens[tl->len++] = (BF_Token){ .op = op, .val = val, .off = off, .arg = arg };
}

static void flush_cell(Opt *o, Cell *c) {
    if (!c->dirty)
        return;
    emit(o, c->known ? OP_SET : OP_ADD, c->off, c->val, 0);
    c->dirty = 0;
    if (!c->known)
        c->val = 0;
}

static void flush_all(Opt *o) {
    for (int i = 0; i < o->n; i++)
        flush_cell(o, &o->c[i]);
}

static void forget(Opt *o) {
    o->n = 0;
    o->all_zero = 0;
}

/* make room for k new cells; may flush and drop knowledge */
static void reserve(Opt *o, int k) {
    if (o->n + k > MAXC) {
        flush_all(o);
        forget(o);
    }
}

static Cell *get(Opt *o, int off) {
    for (int i = 0; i < o->n; i++)
        if (o->c[i].off == off)
            return &o->c[i];
    reserve(o, 1);
    Cell *c = &o->c[o->n++];
    *c = (Cell){ .off = off, .known = o->all_zero };
    return c;
}

static void add(Opt *o, int off, int d) {
    Cell *c = get(o, off);
    c->val += d;
    c->dirty = c->known ? 1 : c->val != 0;
}

static void set(Opt *o, int off, int v) {
    Cell *c = get(o, off);
    c->known = 1;
    c->val = v;
    c->dirty = 1;
}

/* after a loop/scan: everything unknown except the current cell is 0 */
static void after_loop(Opt *o) {
    forget(o);
    o->pos = 0;
    Cell *c = get(o, 0);
    c->known = 1;
}

/* [body] with only +-<>, balanced, odd counter step: a multiply/move loop.
 * Iterations n solve v + n*d == 0 (mod 256), i.e. n = v * (-1/d). */
static int linear_loop(Opt *o, const char *s, size_t i, size_t j) {
    int offs[MAX_LIN], dl[MAX_LIN], n = 0, p = 0, d0 = 0;

    for (size_t k = i + 1; k < j; k++) {
        int d;
        switch (s[k]) {
        case '>': p++; continue;
        case '<': p--; continue;
        case '+': d = 1; break;
        case '-': d = -1; break;
        case '[': case ']': case '.': case ',': return 0;
        default: continue;
        }
        int m = 0;
        while (m < n && offs[m] != p)
            m++;
        if (m == n) {
            if (n == MAX_LIN || p > MAX_POS || p < -MAX_POS)
                return 0;
            offs[n] = p;
            dl[n++] = 0;
        }
        dl[m] += d;
    }
    if (p != 0)
        return 0;
    for (int m = 0; m < n; m++)
        if (offs[m] == 0)
            d0 = dl[m];
    if (!(d0 & 1))
        return 0;

    uint8_t inv = 1;
    while ((uint8_t)(inv * d0) != 1)
        inv++;
    uint8_t mul = -inv;

    reserve(o, n + 1);
    Cell *src = get(o, o->pos);
    if (src->known) {
        uint8_t cnt = src->val * mul;
        for (int m = 0; m < n; m++)
            if (offs[m] != 0)
                add(o, o->pos + offs[m], (uint8_t)(cnt * dl[m]));
    } else {
        uint8_t e = src->val; /* pending delta folds into targets */
        for (int m = 0; m < n; m++) {
            uint8_t f = mul * dl[m];
            if (offs[m] == 0 || f == 0)
                continue;
            Cell *t = get(o, o->pos + offs[m]);
            if (t->known) {
                flush_cell(o, t);
                t->known = 0;
                t->val = 0;
            }
            emit(o, OP_MUL, t->off, f, o->pos);
            t->val += e * f;
            t->dirty = t->val != 0;
        }
    }
    set(o, o->pos, 0);
    return 1;
}

/* [>>], [<], ...: body is only pointer moves with nonzero net */
static int scan_loop(Opt *o, const char *s, size_t i, size_t j) {
    int p = 0;
    for (size_t k = i + 1; k < j; k++) {
        switch (s[k]) {
        case '>': p++; break;
        case '<': p--; break;
        case '+': case '-': case '[': case ']': case '.': case ',': return 0;
        }
    }
    if (p == 0)
        return 0;
    flush_all(o);
    emit(o, OP_SCAN, o->pos, 0, p);
    after_loop(o);
    return 1;
}

BF_TokenList *bf_optimize(const char *s, size_t len) {
    size_t *match = malloc(sizeof(*match) * (len + 1));
    size_t *stack = malloc(sizeof(*stack) * (len + 1));
    assert(match && stack);
    size_t top = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '[')
            stack[top++] = i;
        else if (s[i] == ']') {
            assert(top > 0 && "unbalanced brackets");
            size_t k = stack[--top];
            match[k] = i;
            match[i] = k;
        }
    }
    assert(top == 0 && "unbalanced brackets");

    Opt *o = calloc(1, sizeof(*o));
    assert(o != NULL);
    o->out = calloc(1, sizeof(*o->out));
    assert(o->out != NULL);
    o->all_zero = 1;

    for (size_t i = 0; i < len; i++) {
        switch (s[i]) {
        case '+': add(o, o->pos, 1); break;
        case '-': add(o, o->pos, -1); break;
        case '>':
        case '<':
            o->pos += s[i] == '>' ? 1 : -1;
            if (o->pos > MAX_POS || o->pos < -MAX_POS) {
                flush_all(o);
                emit(o, OP_MOVE, 0, 0, o->pos);
                forget(o);
                o->pos = 0;
            }
            break;

        case '.': {
            int k = 1;
            while (i + 1 < len && s[i + 1] == '.')
                k++, i++;
            flush_cell(o, get(o, o->pos));
            emit(o, OP_OUT, o->pos, 0, k);
            break;
        }

        case ',': {
            int k = 1;
            while (i + 1 < len && s[i + 1] == ',')
                k++, i++;
            Cell *c = get(o, o->pos);
            *c = (Cell){ .off = o->pos };
            emit(o, OP_IN, o->pos, 0, k);
            break;
        }

        case '[': {
            size_t j = match[i];
            Cell *c = get(o, o->pos);
            if (c->known && c->val == 0) { /* dead loop */
                i = j;
                break;
            }
            if (linear_loop(o, s, i, j) || scan_loop(o, s, i, j)) {
                i = j;
                break;
            }
            flush_all(o);
            stack[top++] = o->out->len;
            emit(o, OP_JZ, o->pos, 0, 0);
            forget(o);
            o->pos = 0;
            break;
        }

        case ']': {
            size_t jz = stack[--top];
            flush_all(o);
            Cell *c = get(o, o->pos);
            if (c->known && c->val == 0) {
                /* body always ends on zero: it is an `if`, no back-jump */
                if (o->pos)
                    emit(o, OP_MOVE, 0, 0, o->pos);
            } else {
                emit(o, OP_JNZ, o->pos, 0, jz + 1);
            }
            o->out->tokens[jz].arg = o->out->len;
            after_loop(o);
            break;
        }
        }
    }
    /* pending stores at exit are unobservable: drop them */
    emit(o, OP_END, 0, 0, 0);

    BF_TokenList *tl = o->out;
    free(o);
    free(match);
    free(stack);
    return tl;
}
