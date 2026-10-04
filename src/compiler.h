#ifndef BFI_COMPILER_H
#define BFI_COMPILER_H

#include "scanner.h"

/* Compile optimized IR to x64 assembly (AT&T Syntax) */
int bf_compiler_x64gcc(const BF_Token *tlp, const char *out_path);

#endif /* BFI_COMPILER_H */
