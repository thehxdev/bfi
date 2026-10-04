#include <stdio.h>

/* BFI */
#include "scanner.h"
#include "compiler.h"

/* data pointer lives in callee-saved %rbx */
int bf_compiler_x64gcc(const BF_Token *tk, const char *out_path) {
    FILE *fp = stdout;
    if (out_path) {
        fp = fopen(out_path, "w");
        if (!fp) {
            fprintf(stderr, "[ERROR] Could not open output file: ");
            perror(NULL);
            return 1;
        }
    }

    fprintf(fp,
            "\t.bss\n"
            "\t.lcomm\tbf_tape, 0x%x\n"
            "\t.text\n"
            "\t.globl main\n"
            "\t.type main, @function\n"
            "main:\n"
            "\tpushq\t%%rbx\n"
            "\tleaq\tbf_tape+0x10000(%%rip), %%rbx\n",
            0x10000 + (1 << 22));

    int i;
    for (i = 0; tk[i].op != OP_END; i++) {
        BF_Token t = tk[i];
        fprintf(fp, ".L%d:\n", i);
        switch (t.op) {
        case OP_ADD:
            fprintf(fp, "\taddb\t$%u, %d(%%rbx)\n", t.val, t.off);
            break;
        case OP_SET:
            fprintf(fp, "\tmovb\t$%u, %d(%%rbx)\n", t.val, t.off);
            break;
        case OP_MUL:
            fprintf(fp, "\tmovzbl\t%d(%%rbx), %%eax\n", t.arg);
            if (t.val == 255)
                fprintf(fp, "\tsubb\t%%al, %d(%%rbx)\n", t.off);
            else {
                if (t.val != 1)
                    fprintf(fp, "\timull\t$%u, %%eax, %%eax\n", t.val);
                fprintf(fp, "\taddb\t%%al, %d(%%rbx)\n", t.off);
            }
            break;
        case OP_MOVE:
            fprintf(fp, "\taddq\t$%d, %%rbx\n", t.arg);
            break;
        case OP_OUT:
            for (int k = 0; k < t.arg; k++)
                fprintf(fp, "\tmovzbl\t%d(%%rbx), %%edi\n\tcall\tputchar@PLT\n", t.off);
            break;
        case OP_IN:
            for (int k = 0; k < t.arg; k++)
                fprintf(fp, "\tcall\tgetchar@PLT\n\tmovb\t%%al, %d(%%rbx)\n", t.off);
            break;
        case OP_JZ:
            fprintf(fp, "\taddq\t$%d, %%rbx\n\tcmpb\t$0, (%%rbx)\n\tje\t.L%d\n",
                    t.off, t.arg);
            break;
        case OP_JNZ:
            fprintf(fp, "\taddq\t$%d, %%rbx\n\tcmpb\t$0, (%%rbx)\n\tjne\t.L%d\n",
                    t.off, t.arg);
            break;
        case OP_SCAN:
            fprintf(fp, "\taddq\t$%d, %%rbx\n"
                        "\tjmp\t.Ls%d\n"
                        ".Lt%d:\n\taddq\t$%d, %%rbx\n"
                        ".Ls%d:\n\tcmpb\t$0, (%%rbx)\n\tjne\t.Lt%d\n",
                    t.off, i, i, t.arg, i, i);
            break;
        }
    }

    fprintf(fp,
            ".L%d:\n"
            "\tmovq\tstdout(%%rip), %%rdi\n"
            "\tcall\tfflush@PLT\n"
            "\txorl\t%%eax, %%eax\n"
            "\tpopq\t%%rbx\n"
            "\tret\n"
            "\t.section .note.GNU-stack,\"\",@progbits\n", i);

    if (fp != stdout)
        fclose(fp);
    return 0;
}
