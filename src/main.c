#include <stdio.h>
#include <stdlib.h>

/* BFI */
#include "bfi.h"
#include "log.h"
#include "interpreter.h"
#include "compiler.h"
#include "jit.h"


#define BFI_VERSION "3.3.0"

void usage(void);

int main(int argc, char *argv[]) {
    int err = 0, run = 0, x64asm = 0;
    char *src = NULL, *out = NULL;
    BF_State bf = {0};

    if (argc == 2) {
        run = 1;
    } else if (argc == 3) {
        x64asm = 1;
        out = argv[2];
    } else {
        usage();
        goto exit;
    }
    src = argv[1];

    bf = bf_init(src);
    if (!bf.tl) {
        BF_LOG_ERR("Failed to initialize BFI\n", NULL);
        err = 1;
        goto exit;
    }

    if (run) {
        /* BFI_NOJIT=1 forces the interpreter */
        err = getenv("BFI_NOJIT") ? -1 : bf_jit_execute(bf.tl->tokens);
        if (err < 0)
            err = bf_execute(bf.tl->tokens);
    }
    else if (x64asm)
        err = bf_compiler_x64gcc(bf.tl->tokens, out);

exit:
    return err;
}


void usage(void) {
    fprintf(stderr,
            "BFI v" BFI_VERSION " - https://github.com/thehxdev/bfi\n"
            "Usage:\n"
            "\tInterpreter: bfi <source file>\n"
            "\tx86 ASM Compiler: bfi <source file> <output file>\n"
            );
}
