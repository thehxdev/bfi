#ifndef BFI_OPTIMIZER_H
#define BFI_OPTIMIZER_H

#include <stddef.h>
#include "scanner.h"

/* Compile filtered, bracket-balanced BF commands into optimized IR:
 * - pointer moves folded into cell offsets and loop entry/exit
 * - per-block pending adds/sets with constant propagation
 * - dead loops (cell known zero) removed, dead stores at exit removed
 * - clear / multiply-move loops become SET/MUL (any odd counter step)
 * - scan loops ([>], [<<], ...) become SCAN
 * - loops that provably run at most once lose their back-jump
 * Result ends with OP_END; jump args are token indices. */
BF_TokenList *bf_optimize(const char *src, size_t n);

#endif /* BFI_OPTIMIZER_H */
