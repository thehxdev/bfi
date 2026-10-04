/* Differential test: random BF programs run through a naive reference
 * interpreter, the optimized threaded interpreter, the JIT and the asm
 * compiler; outputs must match. Run with `make test`. */
#undef NDEBUG /* asserts carry side effects here */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include "../src/scanner.h"
#include "../src/optimizer.h"
#include "../src/interpreter.h"
#include "../src/jit.h"
#include "../src/compiler.h"

#define OUTMAX 4096
#define STEPS 200000

/* naive reference; returns 0 if it ran out of steps or left the tape */
static int ref_run(const char *p, char *out, size_t *olen) {
    static unsigned char tape[1 << 16];
    memset(tape, 0, sizeof(tape));
    size_t dp = 1 << 15, n = strlen(p), steps = 0;
    *olen = 0;
    for (size_t ip = 0; ip < n; ip++) {
        if (++steps > STEPS || dp < 1024 || dp > sizeof(tape) - 1024)
            return 0;
        switch (p[ip]) {
        case '>': dp++; break;
        case '<': dp--; break;
        case '+': tape[dp]++; break;
        case '-': tape[dp]--; break;
        case '.': if (*olen == OUTMAX) return 0; out[(*olen)++] = tape[dp]; break;
        case ',': tape[dp] = 0xFF; break; /* EOF from empty stdin */
        case '[':
            if (!tape[dp])
                for (int d = 1; d; ) { ip++; d += (p[ip] == '[') - (p[ip] == ']'); }
            break;
        case ']':
            if (tape[dp])
                for (int d = 1; d; ) { ip--; d += (p[ip] == ']') - (p[ip] == '['); }
            break;
        }
    }
    return 1;
}

static void gen(char *p, int len, int depth) {
    static const char ops[] = "+++---><><.,[";
    int i = 0, open = 0;
    while (i < len - open - 1) {
        char c = ops[rand() % (sizeof(ops) - 1)];
        if (c == '[') {
            if (open >= depth) continue;
            open++;
        } else if (open && rand() % 6 == 0) {
            c = ']';
            open--;
        }
        p[i++] = c;
    }
    while (open--)
        p[i++] = ']';
    p[i] = 0;
}

/* run `fn` with stdout redirected to a temp file, return its contents */
static size_t capture(int (*fn)(const BF_Token *), const BF_Token *tk, char *buf) {
    fflush(stdout);
    FILE *tmp = tmpfile();
    int saved = dup(1);
    dup2(fileno(tmp), 1);
    int rc = fn(tk);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    if (rc) { fprintf(stderr, "backend failed\n"); exit(1); }
    rewind(tmp);
    size_t n = fread(buf, 1, OUTMAX + 1, tmp);
    fclose(tmp);
    return n;
}

static int asm_run(const BF_Token *tk) {
    if (bf_compiler_x64gcc(tk, "/tmp/bfi_test.s"))
        return 1;
    fflush(stdout);
    return system("cc -o /tmp/bfi_test /tmp/bfi_test.s && /tmp/bfi_test </dev/null") != 0;
}

static int checked;

static void check(const char *p, int use_asm) {
    char want[OUTMAX], got[OUTMAX + 1];
    size_t wl;
    if (!ref_run(p, want, &wl))
        return;
    checked++;
    BF_TokenList *tl = bf_optimize(p, strlen(p));
    int (*fns[])(const BF_Token *) = { bf_execute, bf_jit_execute, asm_run };
    for (int f = 0; f < 2 + use_asm; f++) {
        size_t gl = capture(fns[f], tl->tokens, got);
        if (gl != wl || memcmp(want, got, wl)) {
            fprintf(stderr, "MISMATCH backend %d on: %s\n", f, p);
            exit(1);
        }
    }
    free(tl->tokens);
    free(tl);
}

int main(void) {
    assert(freopen("/dev/null", "r", stdin));
    static const char *fixed[] = {
        "++++++++[>++++[>++>+++>+++>+<<<<-]>+>+>->>+[<]<-]>>.>---.+++++++..+++.>>.<-.<.+++.------.--------.>>+.>++.",
        "+++++[>+++<-]>.",            /* multiply */
        "+++[->+++>--<<]>.>.",        /* mul with neg factor */
        "+++[--->+<]>.",              /* odd... counter step 3 needs inverse */
        "++++++[>++<---]>.",          /* no: 6/3 = 2 iterations */
        "+[>+>+<<-]+[>.<[-]]>>.",     /* if-loop */
        "+>+>+>+[<]>.",               /* scan back */
        ">>+<<+[>>]>.",               /* scan by 2 */
        "+[[-]+>+<[-]]",              /* nested clear */
        ",.+.",                       /* EOF handling */
        "+[-<+>]<.",                  /* move left */
        "-[>+<-------]>.",            /* counter -7 on 255 */
    };
    for (size_t i = 0; i < sizeof(fixed) / sizeof(*fixed); i++)
        check(fixed[i], 1);
    printf("fixed programs passed\n");

    srand(12345);
    char p[256];
    for (int i = 0; i < 20000; i++) {
        gen(p, 8 + rand() % 120, 1 + rand() % 4);
        check(p, i < 40);
    }
    printf("fuzz passed (%d programs executed)\n", checked);
    return 0;
}
