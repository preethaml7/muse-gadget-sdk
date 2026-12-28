#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The text is owned by the serialized voice-turn task until reset. */
void cardputer_reply_tts_begin(const char *text);
size_t cardputer_reply_tts_read(int16_t *pcm, size_t frames);
void cardputer_reply_tts_reset(void);

#ifdef __cplusplus
}
#endif
