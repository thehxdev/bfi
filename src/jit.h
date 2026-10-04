#ifndef BFI_JIT_H
#define BFI_JIT_H

#include "scanner.h"

/* JIT-compile and run IR; returns -1 if JIT is unavailable */
int bf_jit_execute(const BF_Token *tlp);

#endif /* BFI_JIT_H */
