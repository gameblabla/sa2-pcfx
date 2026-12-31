/* What only the native build has. */
#include "gen.h"
Data host_read(const char *path); /* not recorded as an input */
void host_record(int on);         /* note the converters' files */
const Map *host_reads(void);
const Map *host_writes(void);
int make_site(int argc, char **argv);
