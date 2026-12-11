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

class OPENAKAO_CLASS_API Akao
{
public:
    OPENAKAO_API Akao();
    Akao(const Akao &) = delete;
    OPENAKAO_API Akao(Akao &&other) noexcept;
    OPENAKAO_API virtual ~Akao();
    OPENAKAO_API Akao &operator=(Akao &&other) noexcept;
    Akao &operator=(const Akao &) = delete;

    OPENAKAO_API static bool is_our_path(const char *p_full_path, const char *p_extension) noexcept;

    OPENAKAO_API void close() noexcept;
    OPENAKAO_API bool open(const char *p_path, bool infinite = false, int default_length = 170000,
                           int default_fade = 10000);
    // Metadata only
    OPENAKAO_API bool open_metadata(const char *p_path, int default_length = 170000,
                                    int default_fade = 10000);
    OPENAKAO_API const char *get_tag(const char *tag_name) const;
    OPENAKAO_API int get_tag_count() const noexcept;
    OPENAKAO_API const char *get_tag_name(int index) const noexcept;
    OPENAKAO_API const char *get_tag_value(int index) const noexcept;
    OPENAKAO_API int decode(int16_t *data, int sample_count);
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
    OPENAKAO_API int get_sample_count() const noexcept;
    OPENAKAO_API int get_sample_rate() const noexcept;
    OPENAKAO_API int get_channel_count() const noexcept;
    OPENAKAO_API int get_bits_per_sample() const noexcept;
    OPENAKAO_API const char *get_last_error() const noexcept;
    OPENAKAO_API const char *get_last_status() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
