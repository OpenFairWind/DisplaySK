/* nmcli terse output (pure, host-tested in players/common/test). */
#include "player_pure.h"

/* Split one terse nmcli line (':' separated, '\:' escaped) into fields. */
int nm_split(char *line, char **f, int max)
{
    int n = 0;
    char *w = line, *start = line;
    f[n++] = start;
    for (char *r = line; *r; r++) {
        if (*r == '\\' && r[1]) { *w++ = *++r; continue; }
        if (*r == ':' && n < max) { *w++ = 0; f[n++] = w; continue; }
        *w++ = *r;
    }
    *w = 0;
    return n;
}

