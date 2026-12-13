#pragma once

#include <stdint.h>
#include <stddef.h>
#if !defined(__cplusplus)
#  include <stdbool.h>
#endif

#if defined(__cplusplus)
extern "C" {
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
#  ifdef OPENAKAO_EXPORTS
#    define OPENAKAO_API __declspec(dllexport)
#  elif defined(OPENAKAO_IMPORTS)
#    define OPENAKAO_API __declspec(dllimport)
#  else
#    define OPENAKAO_API
#  endif
#elif defined(OPENAKAO_EXPORTS) && defined(__GNUC__)
#  define OPENAKAO_API __attribute__((visibility("default")))
#else
#  define OPENAKAO_API
#endif

typedef struct AKAO AKAO;

/*
 * See OpenAkao (openakao.h) for each function. Paths are UTF-8 (on Windows, a path that is not
 * valid UTF-8 is read in the ANSI code page).
 */
OPENAKAO_API bool openakao_is_our_path(const char *p_full_path, const char *p_extension);
OPENAKAO_API AKAO *openakao_create(void);
OPENAKAO_API void openakao_destroy(AKAO *self);
OPENAKAO_API bool openakao_open(AKAO *self, const char *p_path);
OPENAKAO_API bool openakao_open_ext(AKAO *self, const char *p_path, bool infinite,
                                    int default_length, int default_fade);
OPENAKAO_API bool openakao_open_tags(AKAO *self, const char *p_path);
OPENAKAO_API void openakao_close(AKAO *self);
OPENAKAO_API const char *openakao_get_tag(AKAO *self, const char *tag_name);
OPENAKAO_API int openakao_get_tag_count(AKAO *self);
OPENAKAO_API const char *openakao_get_tag_name(AKAO *self, int index);
OPENAKAO_API const char *openakao_get_tag_value(AKAO *self, int index);
OPENAKAO_API bool openakao_write_tags(AKAO *self, const char *p_path, const char *const *tag_names,
                                      const char *const *tag_values, int count);
OPENAKAO_API int openakao_decode(AKAO *self, int16_t *data, int sample_count);
OPENAKAO_API bool openakao_rewind(AKAO *self);
OPENAKAO_API bool openakao_set_tempo(AKAO *self, int value, int transition_ms);
OPENAKAO_API int openakao_get_tempo(AKAO *self);
OPENAKAO_API bool openakao_set_pitch(AKAO *self, int value, int transition_ms);
OPENAKAO_API int openakao_get_pitch(AKAO *self);
OPENAKAO_API bool openakao_set_track_mask(AKAO *self, uint32_t mask);
OPENAKAO_API uint32_t openakao_get_track_mask(AKAO *self);
OPENAKAO_API bool openakao_set_skip_measure(AKAO *self, unsigned int measure);
OPENAKAO_API unsigned int openakao_get_skip_measure(AKAO *self);
OPENAKAO_API bool openakao_set_muted_tracks(AKAO *self, uint32_t mask);
OPENAKAO_API uint32_t openakao_get_muted_tracks(AKAO *self);
OPENAKAO_API uint32_t openakao_get_song_tracks(AKAO *self);
OPENAKAO_API int openakao_get_sample_count(AKAO *self);
OPENAKAO_API int openakao_get_sample_rate(AKAO *self);
OPENAKAO_API int openakao_get_channel_count(AKAO *self);
OPENAKAO_API int openakao_get_bits_per_sample(AKAO *self);
OPENAKAO_API const char *openakao_get_last_error(AKAO *self);

#if defined(__cplusplus)
}
#endif
