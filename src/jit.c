/* x86-64 JIT: translates optimized IR to machine code in an mmap'd buffer.
 * Data pointer lives in %rbx. Returns -1 if unsupported so caller can
 * fall back to the interpreter. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scanner.h"
#include "interpreter.h"
#include "jit.h"

#if defined(__x86_64__) && defined(__unix__)
#include <sys/mman.h>

typedef struct {
    uint8_t *p;
    size_t len, cap;
} Buf;

static void b1(Buf *b, uint8_t x) { b->p[b->len++] = x; }
static void b4(Buf *b, int32_t x) { memcpy(b->p + b->len, &x, 4); b->len += 4; }
static void b8(Buf *b, uint64_t x) { memcpy(b->p + b->len, &x, 8); b->len += 8; }

/* ModRM [rbx+disp] with given reg field; picks disp8 when possible */
static void mem(Buf *b, int reg, int32_t d) {
    if (d == 0) {
        b1(b, (reg << 3) | 3);
    } else if (d >= -128 && d <= 127) {
        b1(b, 0x40 | (reg << 3) | 3);
        b1(b, (uint8_t)d);
    } else {
        b1(b, 0x80 | (reg << 3) | 3);
        b4(b, d);
    }
}

static void add_rbx(Buf *b, int32_t v) {
    if (v == 0)
        return;
    b1(b, 0x48);
    if (v >= -128 && v <= 127) {
        b1(b, 0x83); b1(b, 0xC3); b1(b, (uint8_t)v);
    } else {
        b1(b, 0x81); b1(b, 0xC3); b4(b, v);
    }
}

static void call(Buf *b, void *fn) {
    b1(b, 0x48); b1(b, 0xB8); b8(b, (uint64_t)(uintptr_t)fn); /* mov rax, imm64 */
    b1(b, 0xFF); b1(b, 0xD0);                               /* call rax */
}

static void cmp0(Buf *b) { b1(b, 0x80); b1(b, 0x3B); b1(b, 0x00); } /* cmpb $0,(%rbx) */

/* jcc rel32 to an absolute buffer position (or placeholder) */
static void jcc(Buf *b, uint8_t cc, size_t target) {
    b1(b, 0x0F); b1(b, cc);
    b4(b, (int32_t)(target - (b->len + 4)));
}

static void patch(Buf *b, size_t at, size_t target) {
    int32_t rel = (int32_t)(target - (at + 4));
    memcpy(b->p + at, &rel, 4);
}

static int out_fn(int c) { return putchar(c); }
static int in_fn(void) { return getchar(); }

int bf_jit_execute(const BF_Token *tk) {
    size_t n = 0;
    while (tk[n].op != OP_END)
        n++;

    /* worst case per token: OUT/IN repeated arg times */
    size_t cap = 64;
    for (size_t i = 0; i < n; i++)
        cap += (tk[i].op == OP_OUT || tk[i].op == OP_IN) ? 24u * tk[i].arg + 8 : 40;

    Buf b = { .cap = cap };
    b.p = mmap(NULL, cap, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (b.p == MAP_FAILED)
        return -1;

    size_t *pos = malloc(sizeof(*pos) * (n + 1)); /* code offset of each token */
    unsigned char *tape = bf_tape_alloc();
    if (!pos || !tape) {
        free(pos);
        munmap(b.p, cap);
        return -1;
    }

    b1(&b, 0x53);                         /* push rbx */
    b1(&b, 0x48); b1(&b, 0x89); b1(&b, 0xFB); /* mov rbx, rdi */

    for (size_t i = 0; i < n; i++) {
        BF_Token t = tk[i];
        pos[i] = b.len;
        switch (t.op) {
        case OP_ADD:
            if (t.val == 1) { b1(&b, 0xFE); mem(&b, 0, t.off); }        /* incb */
            else if (t.val == 255) { b1(&b, 0xFE); mem(&b, 1, t.off); } /* decb */
            else { b1(&b, 0x80); mem(&b, 0, t.off); b1(&b, t.val); }
            break;
        case OP_SET:
            b1(&b, 0xC6); mem(&b, 0, t.off); b1(&b, t.val);
            break;
        case OP_MUL:
            b1(&b, 0x0F); b1(&b, 0xB6); mem(&b, 0, t.arg);          /* movzbl arg(rbx),eax */
            if (t.val == 255) {
                b1(&b, 0x28); mem(&b, 0, t.off);                    /* subb al,off(rbx) */
            } else {
                if (t.val == 2) { b1(&b, 0x01); b1(&b, 0xC0); }       /* add eax,eax */
                else if (t.val != 1) { b1(&b, 0x69); b1(&b, 0xC0); b4(&b, t.val); }
                b1(&b, 0x00); mem(&b, 0, t.off);                    /* addb al,off(rbx) */
            }
            break;
        case OP_MOVE:
            add_rbx(&b, t.arg);
            break;
        case OP_OUT:
            for (int k = 0; k < t.arg; k++) {
                b1(&b, 0x0F); b1(&b, 0xB6); mem(&b, 7, t.off);      /* movzbl off(rbx),edi */
                call(&b, (void *)out_fn);
            }
            break;
        case OP_IN:
            for (int k = 0; k < t.arg; k++) {
                call(&b, (void *)in_fn);
                b1(&b, 0x88); mem(&b, 0, t.off);                    /* movb al,off(rbx) */
            }
            break;
        case OP_JZ:
            add_rbx(&b, t.off);
            cmp0(&b);
            jcc(&b, 0x84, 0);                                       /* je (patched below) */
            break;
        case OP_JNZ:
            add_rbx(&b, t.off);
            cmp0(&b);
            jcc(&b, 0x85, pos[t.arg]);                              /* jne body */
            break;
        case OP_SCAN: {
            add_rbx(&b, t.off);
            /* jmp check; L: add rbx,arg; check: cmp; jne L */
            b1(&b, 0xEB);
            size_t j = b.len;
            b1(&b, 0);
            size_t loop = b.len;
            add_rbx(&b, t.arg);
            b.p[j] = (uint8_t)(b.len - (j + 1));
            cmp0(&b);
            b1(&b, 0x75);                                           /* jne rel8 */
            b1(&b, (uint8_t)(int8_t)(loop - (b.len + 1)));
            break;
        }
        }
    }
    pos[n] = b.len;
    for (size_t i = 0; i < n; i++)
        if (tk[i].op == OP_JZ) /* je rel32 is the last 4 bytes before pos[i+1] */
            patch(&b, pos[i + 1] - 4, pos[tk[i].arg]);
    b1(&b, 0x5B); /* pop rbx */
    b1(&b, 0xC3); /* ret */

    int rc = -1;
    if (mprotect(b.p, cap, PROT_READ | PROT_EXEC) == 0) {
        ((void (*)(unsigned char *))(void *)b.p)(tape);
        fflush(stdout);
        rc = 0;
    }
    free(pos);
    bf_tape_free(tape);
    munmap(b.p, cap);
    return rc;
}

#else
int bf_jit_execute(const BF_Token *tk) {
    (void)tk;
    return -1;
}
#endif
