#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include "openakao_c.h"

#if defined(OPENAKAO_EXPORTS) && defined(__GNUC__) && !defined(_WIN32) && !defined(__CYGWIN__)
#  define OPENAKAO_CLASS_API __attribute__((visibility("default")))
#else
#  define OPENAKAO_CLASS_API
#endif

class OPENAKAO_CLASS_API OpenAkao
{
public:
    OPENAKAO_API OpenAkao();
    OpenAkao(const OpenAkao &) = delete;
    OPENAKAO_API OpenAkao(OpenAkao &&other) noexcept;
    OPENAKAO_API virtual ~OpenAkao();
    OPENAKAO_API OpenAkao &operator=(OpenAkao &&other) noexcept;
    OpenAkao &operator=(const OpenAkao &) = delete;

    // True for the extension "akaom" (without the dot, case-insensitive)
    OPENAKAO_API static bool is_our_path(const char *p_full_path, const char *p_extension) noexcept;

    OPENAKAO_API void close() noexcept;
    /*
     * Opens an .akaom file (UTF-8 path) and its _lib files. Duration: tags length and fade, else
     * default_length and default_fade (ms). infinite: the duration is ignored (no fade, a looping
     * song never ends). False on error (get_last_error()).
     */
    OPENAKAO_API bool open(const char *p_path, bool infinite = false, int default_length = 170000,
                           int default_fade = 10000);
    OPENAKAO_API bool open_tags(const char *p_path, int default_length = 170000,
                                    int default_fade = 10000);
    // Value of a tag (name case-insensitive), "" when absent
    OPENAKAO_API const char *get_tag(const char *tag_name) const;
    OPENAKAO_API int get_tag_count() const noexcept;
    OPENAKAO_API const char *get_tag_name(int index) const noexcept;
    OPENAKAO_API const char *get_tag_value(int index) const noexcept;
    /*
     * Renders sample_count samples (stereo, interleaved int16_t, 44100 Hz) to data. data null:
     * skips them, faster. Returns the samples rendered or skipped, fewer at the end of the song,
     * 0 once it is finished, -1 on error. The song ends after length + fade, or once it is
     * finished and silent (reverb tail included).
     */
    OPENAKAO_API int decode(int16_t *data, int sample_count);
    /*
     * Changes tags of an .akaom file (count names and UTF-8 values), without opening it: replaced
     * where they are, else added; an empty value removes the tag. The other tags are kept as
     * written. The file is replaced at once (a temporary file next to it).
     */
    OPENAKAO_API bool write_tags(const char *p_path, const char *const *tag_names,
                                 const char *const *tag_values, int count) noexcept;
    // Back to the beginning of the song
    OPENAKAO_API bool rewind() noexcept;
    /*
     * Tempo, as the game changes it: 0 normal, 1 to 127 faster (x (1 + value / 128)),
     * -1 to -128 slower (x (256 + value) / 256). Reached over transition_ms (0: at once),
     * kept after rewind(). False when the song is not playable.
     */
    OPENAKAO_API bool set_tempo(int value, int transition_ms = 0) noexcept;
    // Current value (moving during a transition)
    OPENAKAO_API int get_tempo() const noexcept;
    /*
     * Pitch, the same way: 0 normal, 1 to 127 higher (up to almost an octave), -1 to -128 lower
     * (down to an octave). At once, it applies to the next notes only, as in the game.
     */
    OPENAKAO_API bool set_pitch(int value, int transition_ms = 0) noexcept;
    OPENAKAO_API int get_pitch() const noexcept;
    /*
     * Tracks to play (bit N: track N, 0: all). FF8: plus track 0, as in its concert. FF7: the
     * other tracks at volume 0. Restarts the song, kept after rewind(). Default: tag _track_mask,
     * else 0. False when the song is not playable or the driver cannot do it.
     */
    OPENAKAO_API bool set_track_mask(uint32_t mask) noexcept;
    OPENAKAO_API uint32_t get_track_mask() const noexcept;
    /*
     * Starts the song at a measure, as FF8's musicskip: the measures before are played at once,
     * without voices (the notes keyed at the end play). 0 or 1: from the start. Restarts the
     * song, kept after rewind(). Default: tag _skip_measure, else 0. False when the song is not
     * playable or the driver cannot do it (FF8 only).
     */
    OPENAKAO_API bool set_skip_measure(unsigned int measure) noexcept;
    OPENAKAO_API unsigned int get_skip_measure() const noexcept;
    /*
     * Tracks at volume 0 (bit N: track N), at once, without restarting the song: they still play
     * (their commands, their voices). Kept after rewind() and set_track_mask(), 0 at open().
     */
    OPENAKAO_API bool set_muted_tracks(uint32_t mask) noexcept;
    OPENAKAO_API uint32_t get_muted_tracks() const noexcept;
    // Tracks of the song (bit N: track N), 0 when not opened with open()
    OPENAKAO_API uint32_t get_song_tracks() const noexcept;
    // Duration (length + fade), in samples
    OPENAKAO_API int get_sample_count() const noexcept;
    OPENAKAO_API int get_sample_rate() const noexcept;
    OPENAKAO_API int get_channel_count() const noexcept;
    OPENAKAO_API int get_bits_per_sample() const noexcept;
    // Error of the last call that failed, "" after a call that succeeded
    OPENAKAO_API const char *get_last_error() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
