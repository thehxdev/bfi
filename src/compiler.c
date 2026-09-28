#include <stdio.h>

/* BFI */
#include "scanner.h"
#include "compiler.h"

/* general purpose register in x64 asm */
#define BF_GEN_REG "r15"


int bf_compiler_x64gcc(BF_Token *tlp, const char *out_path) {
    FILE *fp;
    int i;
    register BF_Token *tks = tlp, t = *tks, *m_t;

    if (out_path) {
        fp = fopen(out_path, "w");
        if (!fp) {
            fprintf(stderr, "[ERROR] Could not open output file: ");
            perror(NULL);
            return 1;
        }
    } else
        fp = stdout;

    fprintf(fp,
            ".equ\tBF_ARR_LEN, 0x10000\n\n"
            "\t.text\n"
            "\t.globl main\n"
            "\t.type main, @function\n"
            "main:\n\t"
            "push\t%%rbp\n\t"
            "movq\t%%rsp, %%rbp\n\t"
            "subq\t$BF_ARR_LEN, %%rsp\n\t"
            "movq\t%%rsp, %%r15\n\n\t"
            );

    while (1) {
        switch (t.op) {
            case CMD_INC_DP: {
                fprintf(fp, "\taddq\t$%u, %%"BF_GEN_REG"\n", t.data);
            }
            break;

            case CMD_DEC_DP: {
                fprintf(fp, "\tsubq\t$%u, %%"BF_GEN_REG"\n", t.data);
            }
            break;

            case CMD_INC_VAL: {
                if (t.offset == 0)
                    fprintf(fp, "\taddb\t$%u, (%%"BF_GEN_REG")\n", t.data);
                else
                    fprintf(fp, "\taddb\t$%u, %d(%%"BF_GEN_REG")\n", t.data, t.offset);
            }
            break;

            case CMD_DEC_VAL: {
                if (t.offset == 0)
                    fprintf(fp, "\tsubb\t$%u, (%%"BF_GEN_REG")\n", t.data);
                else
                    fprintf(fp, "\tsubb\t$%u, %d(%%"BF_GEN_REG")\n", t.data, t.offset);
            }
            break;

            case CMD_OUTPUT: {
                for (i = 0; i < t.data; i++) {
                    fprintf(fp,
                            "\tmovb\t(%%"BF_GEN_REG"), %%dil\n"
                            "\tcallq\tputchar\n");
                }
            }
            break;

            case CMD_INPUT: {
                for (i = 0; i < t.data; i++) {
                    fprintf(fp,
                            "\tcallq\tgetchar\n"
                            "\tmovb\t(%%"BF_GEN_REG"), %%al\n");
                }
            }
            break;

            case CMD_JUMP_FORWARD: {
                m_t = &tlp[t.data];
                fprintf(fp,
                        ".L%u:\n"
                        "\tcmpb\t$0, (%%"BF_GEN_REG")\n"
                        "\tje\t\t.L%u\n",
                        m_t->data,
                        t.data);
            }
            break;

            case CMD_JUMP_BACK: {
                m_t = &tlp[t.data];
                fprintf(fp,
                        "\tcmpb\t$0, (%%"BF_GEN_REG")\n"
                        "\tjne\t\t.L%u\n"
                        ".L%u:\n",
                        t.data,
                        m_t->data);
            }
            break;

            case CMD_EXIT:
                goto exit;

            case CMD_CLEAR: {
                if (t.offset == 0)
                    fprintf(fp, "\tmovb\t$0, (%%"BF_GEN_REG")\n");
                else
                    fprintf(fp, "\tmovb\t$0, %d(%%"BF_GEN_REG")\n", t.offset);
            }
            break;

            case CMD_SET: {
                if (t.offset == 0)
                    fprintf(fp, "\tmovb\t$%u, (%%"BF_GEN_REG")\n", (unsigned char)t.data);
                else
                    fprintf(fp, "\tmovb\t$%u, %d(%%"BF_GEN_REG")\n", (unsigned char)t.data, t.offset);
            }
            break;

            case CMD_SCAN_FWD: {
                static unsigned int scan_fwd_id = 0;
                scan_fwd_id++;
                fprintf(fp,
                        ".Lsf_%u:\n"
                        "\tcmpb\t$0, (%%"BF_GEN_REG")\n"
                        "\tje\t\t.Lsf_end_%u\n"
                        "\taddq\t$%u, %%"BF_GEN_REG"\n"
                        "\tjmp\t\t.Lsf_%u\n"
                        ".Lsf_end_%u:\n",
                        scan_fwd_id, scan_fwd_id, t.data, scan_fwd_id, scan_fwd_id);
            }
            break;

            case CMD_SCAN_BACK: {
                static unsigned int scan_back_id = 0;
                scan_back_id++;
                fprintf(fp,
                        ".Lsb_%u:\n"
                        "\tcmpb\t$0, (%%"BF_GEN_REG")\n"
                        "\tje\t\t.Lsb_end_%u\n"
                        "\tsubq\t$%u, %%"BF_GEN_REG"\n"
                        "\tjmp\t\t.Lsb_%u\n"
                        ".Lsb_end_%u:\n",
                        scan_back_id, scan_back_id, t.data, scan_back_id, scan_back_id);
            }
            break;

            case CMD_ADD_MUL: {
                fprintf(fp,
                        "\tmovzbl\t(%%"BF_GEN_REG"), %%eax\n"
                        "\ttestl\t%%eax, %%eax\n"
                        "\tjz\t\t1f\n");
                if (t.data == 1) {
                    fprintf(fp, "\taddb\t%%al, %d(%%"BF_GEN_REG")\n", t.offset);
                } else if (t.data == -1) {
                    fprintf(fp, "\tsubb\t%%al, %d(%%"BF_GEN_REG")\n", t.offset);
                } else {
                    fprintf(fp,
                            "\timull\t$%d, %%eax, %%eax\n"
                            "\taddb\t%%al, %d(%%"BF_GEN_REG")\n",
                            t.data, t.offset);
                }
                fprintf(fp, "1:\n");
            }
            break;
        } /* end switch(t->op) */
        t = *(++tks);
    } /* end while (t) */

exit:
    fprintf(fp,
            "_exit:\n\t"
            "leave\n\t"
            "xorq\t%%rax, %%rax\n\t"
            "retq\n"
            ".section .note.GNU-stack,\"\",@progbits\n"
            );

    fclose(fp);
    return 0;
}
