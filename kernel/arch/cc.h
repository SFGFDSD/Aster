#pragma once
#include <stdint.h>
#include <sys/types.h>
extern void logk(const char *, ...);
extern void panic(const char *, ...) __attribute__((noreturn));
extern uint32_t random32(void);
#define LWIP_PLATFORM_DIAG(x) logk x
#define LWIP_PLATFORM_ASSERT(msg) panic("lwIP %s:%d %s", __FILE__, __LINE__, msg)
#define LWIP_NO_CTYPE_H 1
#define LWIP_RAND() random32()
#define LWIP_TIMEVAL_PRIVATE 0
#define LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS
#define LWIP_ERRNO_STDINCLUDE 1
#define LWIP_NO_UNISTD_H 1
