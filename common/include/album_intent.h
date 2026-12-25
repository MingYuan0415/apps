#ifndef __ALBUM_INTENT_H__
#define __ALBUM_INTENT_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ALBUM_INTENT_CAPTURE 0x414CU

/** @brief Open the exact published camera capture at the album root. */
typedef struct album_intent
{
    uint32_t generation;
    uint32_t revision;
    char name[16];
} album_intent_t;

#ifdef __cplusplus
}
#endif
#endif /* __ALBUM_INTENT_H__ */
