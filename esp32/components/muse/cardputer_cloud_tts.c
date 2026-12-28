#include "cardputer_cloud_tts.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_util.h"
#include "muse_audio.h"
#include "nvs.h"

#define KEY_CAPACITY 160
#define AUDIO_LIMIT (30 * MUSE_AUDIO_RATE * sizeof(int16_t))

static const char *const TAG = "muse.cloud_tts";
static const char *const NAMESPACE = "muse_cloud_tts";
static const char *const KEY_NAME = "cartesia";
static esp_http_client_handle_t s_http;
static size_t s_bytes;
static bool s_finished;
static bool s_muse_paused;

/*
 * The IDF post-handshake RX buffer needs one contiguous block: a maximum
 * TLS record plus the record and allocator metadata. Reserve it at boot so
 * Wi-Fi and UI heap allocations cannot fragment it. Muse and Cartesia use
 * the slot in sequence. All other allocations use ESP-IDF's internal heap.
 */
static _Alignas(max_align_t) unsigned char s_tls_rx[18 * 1024];
static atomic_bool s_tls_rx_busy;

static void *cardputer_tls_calloc(size_t count, size_t size)
{
    if (size && count > SIZE_MAX / size) return NULL;
    size_t bytes = count * size;
    if (bytes >= CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN && bytes <= sizeof(s_tls_rx)) {
        bool busy = false;
        if (atomic_compare_exchange_strong(&s_tls_rx_busy, &busy, true)) {
            memset(s_tls_rx, 0, sizeof(s_tls_rx));
            return s_tls_rx;
        }
    }
    return heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static void cardputer_tls_free(void *ptr)
{
    if (ptr == s_tls_rx) {
        mbedtls_platform_zeroize(s_tls_rx, sizeof(s_tls_rx));
        atomic_store(&s_tls_rx_busy, false);
    } else {
        heap_caps_free(ptr);
    }
}

void cardputer_tls_memory_init(void)
{
    mbedtls_platform_set_calloc_free(cardputer_tls_calloc, cardputer_tls_free);
}

static bool valid_key(const char *key)
{
    size_t len = strlen(key);
    return len > 15 && len < KEY_CAPACITY && !strncmp(key, "sk_car_", 7) &&
           strspn(key + 7, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == len - 7;
}

bool cardputer_cloud_tts_console(const char *line)
{
    static const char prefix[] = "cartesia_key=";
    if (strncmp(line, prefix, sizeof(prefix) - 1)) return false;
    const char *key = line + sizeof(prefix) - 1;
    nvs_handle_t store;
    esp_err_t err = ESP_ERR_INVALID_ARG;
    if ((!*key || valid_key(key)) && (err = nvs_open(NAMESPACE, NVS_READWRITE, &store)) == ESP_OK) {
        err = *key ? nvs_set_str(store, KEY_NAME, key) : nvs_erase_key(store, KEY_NAME);
        if (err == ESP_ERR_NVS_NOT_FOUND && !*key) err = ESP_OK;
        if (err == ESP_OK) err = nvs_commit(store);
        nvs_close(store);
    }
    printf("@cartesia_key %s\n", err == ESP_OK ? "ok" : "error");
    fflush(stdout);
    return true;
}

static bool authorization(char *out, size_t size)
{
    nvs_handle_t store;
    if (nvs_open(NAMESPACE, NVS_READONLY, &store) != ESP_OK) return false;
    memcpy(out, "Bearer ", 7);
    size -= 7;
    esp_err_t err = nvs_get_str(store, KEY_NAME, out + 7, &size);
    nvs_close(store);
    return err == ESP_OK && valid_key(out + 7);
}

void cardputer_cloud_tts_close(void)
{
    if (s_http) {
        esp_http_client_cleanup(s_http);
        s_http = NULL;
    }
    if (s_muse_paused) {
        s_muse_paused = false;
        cardputer_tts_resume_muse();
    }
    s_bytes = 0;
    s_finished = false;
}

static char *request_body(const char *text)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *output = root ? cJSON_AddObjectToObject(root, "output_format") : NULL;
    bool ok = output &&
              cJSON_AddStringToObject(output, "container", "raw") &&
              cJSON_AddStringToObject(output, "encoding", "pcm_s16le") &&
              cJSON_AddNumberToObject(output, "sample_rate", MUSE_AUDIO_RATE) &&
              cJSON_AddStringToObject(root, "model_id", "sonic-3.6") &&
              cJSON_AddStringToObject(root, "transcript", text) &&
              cJSON_AddStringToObject(root, "voice", "db6b0ed5-d5d3-463d-ae85-518a07d3c2b4") &&
              cJSON_AddStringToObject(root, "language", "en");
    char *body = ok ? cJSON_PrintUnformatted(root) : NULL;
    cJSON_Delete(root);
    return body;
}

bool cardputer_cloud_tts_start(const char *text)
{
    cardputer_cloud_tts_close();
    char auth[7 + KEY_CAPACITY] = {0};
    if (!text || !*text || !authorization(auth, sizeof(auth))) {
        mbedtls_platform_zeroize(auth, sizeof(auth));
        return false;
    }
    char *body = request_body(text);
    if (body) {
        s_muse_paused = cardputer_tts_pause_muse();
        ESP_LOGI(TAG, "Cartesia starting with %zu bytes contiguous RAM",
                 heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
    const esp_http_client_config_t config = {
        .url = "https://api.cartesia.ai/tts/bytes",
        .method = HTTP_METHOD_POST,
        .timeout_ms = 4000,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
        .disable_auto_redirect = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
#if CONFIG_MBEDTLS_DYNAMIC_BUFFER
        .tls_dyn_buf_strategy = HTTP_TLS_DYN_BUF_RX_STATIC,
#endif
    };
    s_http = body ? esp_http_client_init(&config) : NULL;
    bool ok = s_http &&
              esp_http_client_set_header(s_http, "Cartesia-Version", "2026-08-14") == ESP_OK &&
              esp_http_client_set_header(s_http, "Content-Type", "application/json") == ESP_OK &&
              esp_http_client_set_header(s_http, "Authorization", auth) == ESP_OK;
    mbedtls_platform_zeroize(auth, sizeof(auth));
    if (ok) {
        int length = (int)strlen(body);
        ok = esp_http_client_open(s_http, length) == ESP_OK;
        for (int written = 0; ok && written < length;) {
            int n = esp_http_client_write(s_http, body + written, length - written);
            if (n <= 0) ok = false;
            else written += n;
        }
        cJSON_free(body);
        body = NULL;
        if (ok) {
            ok = esp_http_client_fetch_headers(s_http) >= 0 || esp_http_client_is_chunked_response(s_http);
            int status = esp_http_client_get_status_code(s_http);
            ok = ok && status == 200;
            if (!ok) ESP_LOGW(TAG, "Cartesia status %d", status);
        }
    }
    cJSON_free(body);
    if (!ok) {
        cardputer_cloud_tts_close();
        ESP_LOGW(TAG, "Cloud speech unavailable, using local speech");
    }
    return ok;
}

size_t cardputer_cloud_tts_read(int16_t *pcm, size_t frames)
{
    if (!s_http || !frames || s_finished) return 0;
    size_t bytes = frames * sizeof(*pcm);
    if (bytes > AUDIO_LIMIT - s_bytes) bytes = AUDIO_LIMIT - s_bytes;
    size_t used = 0;
    while (used < bytes) {
        int n = esp_http_client_read(s_http, (char *)pcm + used, bytes - used);
        if (n <= 0) break;
        used += n;
    }
    s_bytes += used;
    if (used < bytes && esp_http_client_is_complete_data_received(s_http)) {
        ESP_LOGI(TAG, "Cartesia response complete: %zu PCM bytes", s_bytes);
        s_finished = true;
    } else if (used < bytes || s_bytes == AUDIO_LIMIT) {
        ESP_LOGW(TAG, "Cartesia response incomplete after %zu PCM bytes", s_bytes);
        s_finished = true;
    }
    return used / sizeof(*pcm);
}
