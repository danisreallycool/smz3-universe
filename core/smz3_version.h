#ifndef SMZ3_VERSION_H
#define SMZ3_VERSION_H

/* The release tag, passed in by the builds from git; a build outside git says "dev". */
#ifndef SMZ3_VERSION
#define SMZ3_VERSION "dev"
#endif

#include <string.h>

/* Where every self-update comes from, whatever base the server's /api/version names. */
#define SMZ3_RELEASE_BASE "https://github.com/doctor-utsugi/smz3-universe/releases/download/v"

/* 1 when base is SMZ3_RELEASE_BASE, a version ("0.16.0") and "/", with nothing after it. */
static inline int smz3_release_base_ok(const char *base)
{
    size_t n = sizeof SMZ3_RELEASE_BASE - 1, i = n;
    if (!base || strncmp(base, SMZ3_RELEASE_BASE, n) || base[n] < '0' || base[n] > '9') return 0;
    while ((base[i] >= '0' && base[i] <= '9') || base[i] == '.') i++;
    return base[i] == '/' && !base[i + 1];
}

#endif
