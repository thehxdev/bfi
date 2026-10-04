#ifndef BFI_INTERPTRETER_H
#define BFI_INTERPTRETER_H

#include "scanner.h"

/* zeroed tape with guard space below cell 0; pointer is cell 0 */
unsigned char *bf_tape_alloc(void);
void bf_tape_free(unsigned char *tape);

/* execute optimized IR (threaded interpreter) */
int bf_execute(const BF_Token *tlp);

#endif /* BFI_INTERPTRETER_H */
