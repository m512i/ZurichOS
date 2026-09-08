#ifndef _STRINGS_H
#define _STRINGS_H

#include "string.h"

#define bcmp(s1, s2, n) memcmp((s1), (s2), (n))
#define bcopy(src, dst, n) memmove((dst), (src), (n))
#define bzero(s, n) memset((s), 0, (n))
#define index(s, c) strchr((s), (c))
#define rindex(s, c) strrchr((s), (c))

#endif