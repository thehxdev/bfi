#include <stdio.h>

/* BFI */
#include "scanner.h"
#include "interpreter.h"

/* Capacity of BrainFuck data array */
#define BF_ARR_CAP (0x10000)

/* execute BF commands */
int bf_execute(BF_Token *tlp) {
    unsigned int ip = 0, dp = 0;
    unsigned char arr[BF_ARR_CAP] = { 0 };

#if defined(__GNUC__) || defined(__clang__)
    static const void * const dispatch_table[256] = {
        [CMD_EXIT] = &&do_exit,
        ['>'] = &&do_inc_dp,
        ['<'] = &&do_dec_dp,
        ['+'] = &&do_inc_val,
        ['-'] = &&do_dec_val,
        ['.'] = &&do_output,
        [','] = &&do_input,
        ['['] = &&do_jump_fwd,
        [']'] = &&do_jump_back,
        [CMD_CLEAR] = &&do_clear,
        [CMD_SET] = &&do_set,
        [CMD_SCAN_FWD] = &&do_scan_fwd,
        [CMD_SCAN_BACK] = &&do_scan_back,
        [CMD_ADD_MUL] = &&do_add_mul,
    };

    #define DISPATCH() goto *dispatch_table[tlp[ip].op]

    DISPATCH();

do_inc_dp:
    dp += tlp[ip].data;
    ip++;
    DISPATCH();

do_dec_dp:
    dp -= tlp[ip].data;
    ip++;
    DISPATCH();

do_inc_val:
    arr[dp + tlp[ip].offset] += tlp[ip].data;
    ip++;
    DISPATCH();

do_dec_val:
    arr[dp + tlp[ip].offset] -= tlp[ip].data;
    ip++;
    DISPATCH();

do_jump_fwd:
    if (arr[dp] == 0)
        ip = tlp[ip].data;
    ip++;
    DISPATCH();

do_jump_back:
    if (arr[dp] != 0)
        ip = tlp[ip].data;
    ip++;
    DISPATCH();

do_output:
    for (int i = 0; i < tlp[ip].data; i++)
        putchar(arr[dp]);
    ip++;
    DISPATCH();

do_input:
    for (int i = 0; i < tlp[ip].data; i++)
        arr[dp] = getchar();
    ip++;
    DISPATCH();

do_clear:
    arr[dp + tlp[ip].offset] = 0;
    ip++;
    DISPATCH();

do_set:
    arr[dp + tlp[ip].offset] = (unsigned char)tlp[ip].data;
    ip++;
    DISPATCH();

do_scan_fwd:
    while (arr[dp])
        dp += tlp[ip].data;
    ip++;
    DISPATCH();

do_scan_back:
    while (arr[dp])
        dp -= tlp[ip].data;
    ip++;
    DISPATCH();

do_add_mul:
    {
        unsigned char v = arr[dp];
        if (v) {
            int32_t f = tlp[ip].data;
            int16_t off = tlp[ip].offset;
            if (f == 1)
                arr[dp + off] += v;
            else if (f == -1)
                arr[dp + off] -= v;
            else
                arr[dp + off] += (unsigned char)(v * f);
        }
    }
    ip++;
    DISPATCH();

do_exit:
    return 0;

#else
    BF_Token t;
    while (1) {
        t = tlp[ip];
        switch (t.op) {
            case '>':
                dp += t.data; break;

            case '<':
                dp -= t.data; break;

            case '+':
                arr[dp + t.offset] += t.data; break;

            case '-':
                arr[dp + t.offset] -= t.data; break;

            case '[':
                if (arr[dp] == 0)
                    ip = t.data;
                break;

            case ']':
                if (arr[dp] != 0)
                    ip = t.data;
                break;

            case '.':
                while (t.data--)
                    putchar(arr[dp]);
                break;

            case ',':
                while (t.data--)
                    arr[dp] = getchar();
                break;

            case CMD_EXIT:
                return 0;

            case CMD_CLEAR:
                arr[dp + t.offset] = 0;
                break;

            case CMD_SET:
                arr[dp + t.offset] = (unsigned char)t.data;
                break;

            case CMD_SCAN_FWD:
                while (arr[dp])
                    dp += t.data;
                break;

            case CMD_SCAN_BACK:
                while (arr[dp])
                    dp -= t.data;
                break;

            case CMD_ADD_MUL: {
                unsigned char v = arr[dp];
                if (v) {
                    int32_t f = t.data;
                    int16_t off = t.offset;
                    if (f == 1)
                        arr[dp + off] += v;
                    else if (f == -1)
                        arr[dp + off] -= v;
                    else
                        arr[dp + off] += (unsigned char)(v * f);
                }
                break;
            }
        }

        ip++;
    }
#endif
}
