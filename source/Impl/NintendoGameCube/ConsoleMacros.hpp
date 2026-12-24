/* The console's libraries define macros under names a program wants for itself. newlib's character classes are as short as _X
    and _P, libogc has FIXED. This header reads what defines and needs them first, then removes them. The compiler includes it
    ahead of every C++ file (CMakeLists.txt)
*/
#pragma once
#include <ios> //its character classes are built from newlib's macros
#include <cctype>
#include <gctypes.h>
#include <gcbool.h>

#undef _U
#undef _L
#undef _N
#undef _S
#undef _P
#undef _C
#undef _X
#undef _B
#undef FIXED