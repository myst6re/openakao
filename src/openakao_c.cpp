#include "openakao/openakao_c.h"
#include "openakao/openakao.h"

#include <new>

template<typename T, typename F>
static T guarded(T error_value, F &&function) noexcept
{
    try {
        return function();
    } catch (...) {
        return error_value;
    }
}

struct AKAO : OpenAkao
{
    using OpenAkao::OpenAkao;
};

extern "C" {

bool openakao_is_our_path(const char *p_full_path, const char *p_extension)
{
    return OpenAkao::is_our_path(p_full_path, p_extension);
}

AKAO *openakao_create(void)
{
    return new (std::nothrow) AKAO();
}

void openakao_destroy(AKAO *self)
{
    delete self;
}

bool openakao_open(AKAO *self, const char *p_path)
{
    return self != nullptr && guarded(false, [&] { return self->open(p_path); });
}

bool openakao_open_ext(AKAO *self, const char *p_path, bool infinite, int default_length,
                       int default_fade)
{
    return self != nullptr && guarded(false, [&] {
               return self->open(p_path, infinite, default_length, default_fade);
           });
}

bool openakao_open_tags(AKAO *self, const char *p_path)
{
    return self != nullptr && guarded(false, [&] { return self->open_tags(p_path); });
}

void openakao_close(AKAO *self)
{
    if (self != nullptr) {
        self->close();
    }
}

const char *openakao_get_tag(AKAO *self, const char *tag_name)
{
    return self != nullptr ? guarded<const char *>("", [&] { return self->get_tag(tag_name); })
                           : "";
}

int openakao_get_tag_count(AKAO *self)
{
    return self != nullptr ? self->get_tag_count() : 0;
}

const char *openakao_get_tag_name(AKAO *self, int index)
{
    return self != nullptr ? self->get_tag_name(index) : "";
}

const char *openakao_get_tag_value(AKAO *self, int index)
{
    return self != nullptr ? self->get_tag_value(index) : "";
}

bool openakao_write_tags(AKAO *self, const char *p_path, const char *const *tag_names,
                         const char *const *tag_values, int count)
{
    return self != nullptr && self->write_tags(p_path, tag_names, tag_values, count);
}

int openakao_decode(AKAO *self, int16_t *data, int sample_count)
{
    return self != nullptr ? guarded(-1, [&] { return self->decode(data, sample_count); }) : -1;
}

bool openakao_rewind(AKAO *self)
{
    return self != nullptr && self->rewind();
}

bool openakao_set_tempo(AKAO *self, int value, int transition_ms)
{
    return self != nullptr && self->set_tempo(value, transition_ms);
}

int openakao_get_tempo(AKAO *self)
{
    return self != nullptr ? self->get_tempo() : 0;
}

bool openakao_set_pitch(AKAO *self, int value, int transition_ms)
{
    return self != nullptr && self->set_pitch(value, transition_ms);
}

int openakao_get_pitch(AKAO *self)
{
    return self != nullptr ? self->get_pitch() : 0;
}

bool openakao_set_track_mask(AKAO *self, uint32_t mask)
{
    return self != nullptr && self->set_track_mask(mask);
}

uint32_t openakao_get_track_mask(AKAO *self)
{
    return self != nullptr ? self->get_track_mask() : 0;
}

bool openakao_set_skip_measure(AKAO *self, unsigned int measure)
{
    return self != nullptr && self->set_skip_measure(measure);
}

unsigned int openakao_get_skip_measure(AKAO *self)
{
    return self != nullptr ? self->get_skip_measure() : 0;
}

bool openakao_set_muted_tracks(AKAO *self, uint32_t mask)
{
    return self != nullptr && self->set_muted_tracks(mask);
}

uint32_t openakao_get_muted_tracks(AKAO *self)
{
    return self != nullptr ? self->get_muted_tracks() : 0;
}

uint32_t openakao_get_song_tracks(AKAO *self)
{
    return self != nullptr ? self->get_song_tracks() : 0;
}

int openakao_get_sample_count(AKAO *self)
{
    return self != nullptr ? self->get_sample_count() : 0;
}

int openakao_get_sample_rate(AKAO *self)
{
    return self != nullptr ? self->get_sample_rate() : 0;
}

int openakao_get_channel_count(AKAO *self)
{
    return self != nullptr ? self->get_channel_count() : 0;
}

int openakao_get_bits_per_sample(AKAO *self)
{
    return self != nullptr ? self->get_bits_per_sample() : 0;
}

const char *openakao_get_last_error(AKAO *self)
{
    return self != nullptr ? self->get_last_error() : "No object";
}
}
