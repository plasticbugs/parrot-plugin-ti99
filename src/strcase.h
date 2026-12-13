// strcasecmp() and strncasecmp(): from <strings.h>, or, when the simulator
// is built with Visual C++ (which has no <strings.h>), the same functions
// under its own names
#ifndef STRCASE_H
#define STRCASE_H
#ifdef _MSC_VER
#include <string.h>
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif
#endif
