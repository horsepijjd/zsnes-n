/* Forced into every C source of the Win32s build. The VC6 C runtime does not see variables that
   _putenv adds on Windows NT 3.1 (its KERNEL32 has no GetEnvironmentStringsW), and Windows 3.1
   programs cannot be given variables of their own at all. W32sGetenv (w32slink.cpp) looks in the
   [Environment] section of <exe>.INI, then in the process environment. */
#ifndef W32SENV_H
#define W32SENV_H
#include <stdlib.h>
#ifdef __cplusplus
extern "C"
#endif
char *W32sGetenv(const char *name);
#define getenv W32sGetenv
#endif
