#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include "../src/scanner.h"
#include "../src/interpreter.h"
#include "../src/compiler.h"
#include "../src/optimizer.h"
#include "../src/bfi.h"

int main(void) {
    /* Test basic execution sanity */
    BF_State s = bf_init("examples/helloWorld.bf");
    assert(s.tl != NULL);
    assert(s.tl->tokens != NULL);
    int ret = bf_execute(s.tl->tokens);
    assert(ret == 0);
    printf("Sanity test passed.\n");

    /* Test IR Opcodes: SET, ADD_MUL, CLEAR, SCAN_FWD, SCAN_BACK */
    BF_Token test_ops[] = {
        { .op = CMD_SET, .data = 10, .offset = 0 },         /* arr[0] = 10 */
        { .op = CMD_ADD_MUL, .data = 2, .offset = 1 },      /* arr[1] += arr[0]*2 = 20 */
        { .op = CMD_ADD_MUL, .data = 3, .offset = 2 },      /* arr[2] += arr[0]*3 = 30 */
        /* Now arr[0]=10, arr[1]=20, arr[2]=30, arr[3]=0 */
        { .op = CMD_SCAN_FWD, .data = 1, .offset = 0 },     /* dp moves 0->1->2->3, stops at arr[3]==0 */
        { .op = CMD_DEC_DP, .data = 2, .offset = 0 },       /* dp = 1 */
        { .op = CMD_SET, .data = 0, .offset = 0 },          /* arr[1] = 0 */
        { .op = CMD_INC_DP, .data = 1, .offset = 0 },       /* dp = 2 (arr[2] == 30) */
        { .op = CMD_SCAN_BACK, .data = 1, .offset = 0 },    /* dp moves 2->1, stops at arr[1]==0 */
        { .op = CMD_CLEAR, .data = 0, .offset = 0 },        /* arr[1] = 0 */
        { .op = CMD_EXIT, .data = 0, .offset = 0 }
    };
    ret = bf_execute(test_ops);
    assert(ret == 0);
    printf("Opcode execution test passed.\n");

    /* Test compiler output with new opcodes */
    ret = bf_compiler_x64gcc(test_ops, "/tmp/test_opt.s");
    assert(ret == 0);
    int compile_res = system("cc /tmp/test_opt.s -o /tmp/test_opt_bin && /tmp/test_opt_bin");
    assert(compile_res == 0);
    system("rm -f /tmp/test_opt.s /tmp/test_opt_bin");
    printf("Opcode assembly test passed.\n");

    /* Test optimizer passes */
    {
        /* 1. Cancellation: +++-- should become + 1 */
        const char *code1 = "+++--";
        BF_TokenList *tl1 = bf_scan_cmds(code1, strlen(code1));
        BF_TokenList *opt1 = bf_optimize(tl1);
        assert(opt1->tokens[0].op == '+');
        assert(opt1->tokens[0].data == 1);
        assert(opt1->tokens[1].op == CMD_EXIT);
        printf("Test cancellation (+/-) passed.\n");

        /* 2. Cancellation: >>>><< should become > 2 */
        const char *code2 = ">>>><<";
        BF_TokenList *tl2 = bf_scan_cmds(code2, strlen(code2));
        BF_TokenList *opt2 = bf_optimize(tl2);
        assert(opt2->tokens[0].op == '>');
        assert(opt2->tokens[0].data == 2);
        assert(opt2->tokens[1].op == CMD_EXIT);
        printf("Test cancellation (>/<) passed.\n");

        /* 3. Dead loop at start: [->+<] should be eliminated */
        const char *code3 = "[->+<]++";
        BF_TokenList *tl3 = bf_scan_cmds(code3, strlen(code3));
        BF_TokenList *opt3 = bf_optimize(tl3);
        assert(opt3->tokens[0].op == '+');
        assert(opt3->tokens[0].data == 2);
        assert(opt3->tokens[1].op == CMD_EXIT);
        printf("Test dead loop elimination passed.\n");

        /* 4. Clear loop: [-] should become CMD_CLEAR */
        const char *code4 = "+[-]";
        BF_TokenList *tl4 = bf_scan_cmds(code4, strlen(code4));
        BF_TokenList *opt4 = bf_optimize(tl4);
        assert(opt4->tokens[0].op == '+');
        assert(opt4->tokens[1].op == CMD_CLEAR);
        assert(opt4->tokens[2].op == CMD_EXIT);
        printf("Test clear loop passed.\n");

        /* 5. Set value: [-]+++++ should become CMD_SET 5 */
        const char *code5 = "+[-]+++++";
        BF_TokenList *tl5 = bf_scan_cmds(code5, strlen(code5));
        BF_TokenList *opt5 = bf_optimize(tl5);
        assert(opt5->tokens[0].op == '+');
        assert(opt5->tokens[1].op == CMD_SET);
        assert(opt5->tokens[1].data == 5);
        assert(opt5->tokens[2].op == CMD_EXIT);
        printf("Test set value folding passed.\n");

        /* 6. Scan loops: [>] and [<] */
        const char *code6 = "+[>>>>>>>>>]+[<<<<<<<<<]";
        BF_TokenList *tl6 = bf_scan_cmds(code6, strlen(code6));
        BF_TokenList *opt6 = bf_optimize(tl6);
        assert(opt6->tokens[1].op == CMD_SCAN_FWD);
        assert(opt6->tokens[1].data == 9);
        assert(opt6->tokens[3].op == CMD_SCAN_BACK);
        assert(opt6->tokens[3].data == 9);
        printf("Test scan loops passed.\n");

        /* 7. Linear loop: [->++>+++<<] */
        const char *code7 = "+[->++>+++<<]";
        BF_TokenList *tl7 = bf_scan_cmds(code7, strlen(code7));
        BF_TokenList *opt7 = bf_optimize(tl7);
        /* token 0: + 1 */
        /* token 1: CMD_ADD_MUL offset=1 data=2 */
        /* token 2: CMD_ADD_MUL offset=2 data=3 */
        /* token 3: CMD_CLEAR */
        assert(opt7->tokens[1].op == CMD_ADD_MUL);
        assert(opt7->tokens[1].offset == 1);
        assert(opt7->tokens[1].data == 2);
        assert(opt7->tokens[2].op == CMD_ADD_MUL);
        assert(opt7->tokens[2].offset == 2);
        assert(opt7->tokens[2].data == 3);
        assert(opt7->tokens[3].op == CMD_CLEAR);
        printf("Test linear multiply-add loop passed.\n");

        /* 8. Balanced shift folding: >[-]< and >>>>[-]++++<<<< */
        const char *code8 = "+>[-]<";
        BF_TokenList *tl8 = bf_scan_cmds(code8, strlen(code8));
        BF_TokenList *opt8 = bf_optimize(tl8);
        assert(opt8->tokens[0].op == '+');
        assert(opt8->tokens[0].offset == 0);
        assert(opt8->tokens[1].op == CMD_CLEAR);
        assert(opt8->tokens[1].offset == 1);
        assert(opt8->tokens[2].op == CMD_EXIT);
        printf("Test balanced shift folding passed.\n");
    }

    return 0;
}
