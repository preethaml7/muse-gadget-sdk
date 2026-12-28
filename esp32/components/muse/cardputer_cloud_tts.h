#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void cardputer_tls_memory_init(void);

/* The Cardputer shares internal RAM between Muse and Cartesia. */
bool cardputer_tts_pause_muse(void);
void cardputer_tts_resume_muse(void);

bool cardputer_cloud_tts_console(const char *line);
bool cardputer_cloud_tts_start(const char *text);
size_t cardputer_cloud_tts_read(int16_t *pcm, size_t frames);
void cardputer_cloud_tts_close(void);

#ifdef __cplusplus
}
#endif
