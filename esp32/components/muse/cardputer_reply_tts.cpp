#include "cardputer_reply_tts.h"
#include "cardputer_cloud_tts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "esp_log.h"
#include "muse_audio.h"
#include "tts/tts.h"

namespace {
constexpr size_t kArenaSizes[] = {8192, 6144, 4096};
constexpr size_t kPhraseSize = 64;
constexpr size_t kFrames = 160;
const char *const kTag = "jolly.tts";
const auto s_voice = tts::DefaultVoiceParams();
std::optional<tts::StreamSynth> s_synth;
uint8_t *s_arena;
const char *s_next;
bool s_playing;
bool s_try_cloud;
bool s_cloud;
bool s_cloud_played;
float s_samples[kFrames];

bool whitespace(char c)
{
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool next_phrase()
{
    while (*s_next) {
        while (whitespace(*s_next)) ++s_next;
        if (!*s_next) return false;

        size_t first_word = 0;
        while (s_next[first_word] && !whitespace(s_next[first_word])) ++first_word;
        if (first_word >= kPhraseSize) {
            s_next += first_word;
            continue;
        }
        size_t length = first_word;
        while (s_next[length] && length < kPhraseSize - 1) {
            size_t end = length;
            while (whitespace(s_next[end])) ++end;
            if (!s_next[end]) break;
            while (s_next[end] && !whitespace(s_next[end])) ++end;
            if (end >= kPhraseSize) break;
            length = end;
        }

        char phrase[kPhraseSize];
        for (;;) {
            memcpy(phrase, s_next, length);
            phrase[length] = '\0';
            tts::StreamOptions opts;
            opts.sample_rate = MUSE_AUDIO_RATE;
            opts.speed = 1.15f;
            opts.question = phrase[length - 1] == '?';
            if (s_synth->BeginText(phrase, opts) == tts::kStreamOk) {
                s_next += length;
                return true;
            }
            if (length == first_word) {
                opts.speed = 1.65f;
                if (s_synth->BeginText(phrase, opts) == tts::kStreamOk) {
                    s_next += length;
                    return true;
                }
                break;
            }
            while (length > first_word && !whitespace(s_next[length - 1])) --length;
            while (length > first_word && whitespace(s_next[length - 1])) --length;
        }
        s_next += first_word;
    }
    return false;
}
}  // namespace

void cardputer_reply_tts_reset()
{
    cardputer_cloud_tts_close();
    s_try_cloud = s_cloud = s_cloud_played = false;
    s_synth.reset();
    free(s_arena);
    s_arena = nullptr;
    s_next = nullptr;
    s_playing = false;
}

void cardputer_reply_tts_begin(const char *text)
{
    cardputer_reply_tts_reset();
    if (text && *text) {
        s_next = text;
        s_try_cloud = true;
    }
}

size_t cardputer_reply_tts_read(int16_t *pcm, size_t frames)
{
    if (!s_next || !pcm || !frames) return 0;
    if (s_try_cloud) {
        s_try_cloud = false;
        s_cloud = cardputer_cloud_tts_start(s_next);
    }
    if (s_cloud) {
        size_t cloud_frames = cardputer_cloud_tts_read(pcm, frames);
        if (cloud_frames) {
            if (!s_cloud_played) ESP_LOGI(kTag, "Playing Cartesia audio");
            s_cloud_played = true;
            return cloud_frames;
        }
        if (s_cloud_played) {
            cardputer_reply_tts_reset();
            return 0;
        }
        cardputer_cloud_tts_close();
        s_cloud = false;
    }
    if (!s_synth) {
        for (size_t size : kArenaSizes) {
            s_arena = static_cast<uint8_t *>(malloc(size));
            if (s_arena) {
                s_synth.emplace(s_voice, s_arena, size);
                break;
            }
        }
        if (!s_synth) {
            ESP_LOGW(kTag, "No memory for speech");
            cardputer_reply_tts_reset();
            return 0;
        }
    }
    if (!s_playing || s_synth->done()) {
        s_playing = next_phrase();
        if (!s_playing) {
            cardputer_reply_tts_reset();
            return 0;
        }
    }
    int n = s_synth->Read(s_samples, static_cast<int>(std::min(frames, kFrames)));
    for (int i = 0; i < n; ++i) {
        pcm[i] = static_cast<int16_t>(std::lround(std::clamp(s_samples[i], -1.0f, 1.0f) * 30000.0f));
    }
    return static_cast<size_t>(n);
}
