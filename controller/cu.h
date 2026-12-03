/* Shared Windows preamble - include FIRST in every translation unit that
   touches Win32, before <windows.h> (and before <winsock2.h>).
   One place for the build-wide defines that used to live in build.bat:
   UNICODE/_UNICODE make generic-text Win32 APIs resolve to their W
   variants; _WIN32_WINNT targets Windows 7+. */
#ifndef CU_H
#define CU_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#endif
