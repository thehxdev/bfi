#ifndef BFI_OPTIMIZER_H
#define BFI_OPTIMIZER_H

#include "scanner.h"

/* Optimize BF token stream:
 * - cancellation and merging of adjacent pointer and value shifts
 * - dead loop elimination
 * - idiom recognition: clear loop ([-]), set value ([-]+++),
 *   scan loops ([>], [<]), and linear multiply/move loops ([->+<]).
 */
BF_TokenList *bf_optimize(BF_TokenList *tl);

#endif /* BFI_OPTIMIZER_H */
