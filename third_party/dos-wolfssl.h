/* Watt-32 defines these macros in sys/cdefs.h. Let wolfSSL use its own
   constant-time implementations. DJGPP COFF supports up to 16-byte alignment. */
#include <sys/cdefs.h>
#undef min
#undef max
#define ALIGN32 ALIGN16
#define ALIGN64 ALIGN16
#define ALIGN128 ALIGN16
#define ALIGN256 ALIGN16
int DOSNetRandomSeed(unsigned char *, unsigned int);
