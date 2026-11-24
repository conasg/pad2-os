#ifndef PAD2_SHUTDOWN_TYPES_H
#define PAD2_SHUTDOWN_TYPES_H
#if defined(PAD2_EDK2) && !defined(PAD2_AUDIT_HOST_TEST)
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
typedef UINT8 uint8_t;typedef UINT16 uint16_t;typedef UINT32 uint32_t;typedef UINT64 uint64_t;
typedef UINTN size_t;
#ifndef UINT64_C
#define UINT64_C(v) v##ULL
#endif
#ifndef UINT64_MAX
#define UINT64_MAX MAX_UINT64
#endif
#ifndef memcpy
#define memcpy CopyMem
#endif
#ifndef memcmp
#define memcmp CompareMem
#endif
#ifndef memset
static inline void *Pad2SetBytes(void *p,int value,size_t n){SetMem(p,n,(UINT8)value);return p;}
#define memset Pad2SetBytes
#endif
#else
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#endif
#endif
