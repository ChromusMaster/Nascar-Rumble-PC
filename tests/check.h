/* Counters and checks shared by the files of nrtests. */
#ifndef NR_CHECK_H
#define NR_CHECK_H

#include <stdio.h>

extern int g_pass, g_fail, g_skip;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; fprintf(stderr, "  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { unsigned long long _a = (unsigned long long)(a), _b = (unsigned long long)(b); \
    if (_a == _b) g_pass++; else { g_fail++; fprintf(stderr, "  FAILED %s:%d: %s == %s (%llX != %llX)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)

#endif
