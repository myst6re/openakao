#ifdef _WIN32
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# include <winsock2.h>
// MinGW do not have any poll(), fix a warning with vlc_poll()
static inline int poll(struct pollfd *fds, unsigned nfds, int timeout)
{
    return WSAPoll(fds, nfds, timeout);
}
#endif

#include <vlc_common.h>
#include <vlc_plugin.h>
#include <vlc_demux.h>
#include <vlc_es.h>
#include <vlc_block.h>
#include <vlc_url.h>
#include <vlc_meta.h>
#include <vlc_input_item.h>
#include <vlc_arrays.h>
#include <vlc_charset.h>

#include <openakao/openakao_c.h>

// Not defined by every VLC 3.0 SDK (vlc_mtime.h of recent 3.0.x only)
#ifndef VLC_TICK_FROM_MS
#define VLC_TICK_FROM_MS(ms) ((vlc_tick_t)(ms) * (CLOCK_FREQ / 1000))
#endif

#define SAMPLES_PER_CHUNK 1024
#define MAX_CHANNELS 2

// VLC 4 no longer declares demux_sys_t
typedef struct demux_sys_t demux_sys_t;

struct demux_sys_t {
    AKAO *handle;
    es_out_id_t *es;
    date_t pts;
    vlc_tick_t duration;
    uint64_t current_sample;
    int channels;
    int16_t pcm[SAMPLES_PER_CHUNK * MAX_CHANNELS];
};

static int Open(vlc_object_t *obj);
static void Close(vlc_object_t *obj);
static int Demux(demux_t *demux);
static int Control(demux_t *demux, int query, va_list args);
static int WriteMeta(vlc_object_t *obj);

#define TEMPO_TEXT "Tempo"
#define TEMPO_LONGTEXT "Tempo as the game changes it: 0 for the normal tempo, " \
    "1 to 127 faster (up to almost twice), -1 to -128 slower (down to half)."
#define PITCH_TEXT "Pitch"
#define PITCH_LONGTEXT "Pitch as the game changes it: 0 for the normal pitch, " \
    "1 to 127 higher (up to almost an octave), -1 to -128 lower (down to an octave)."

vlc_module_begin()
    set_shortname("OpenAKAO")
    set_description("AKAO music (Final Fantasy VII and VIII) VLC plugin using OpenAKAO")
    set_capability("demux", 100)
    add_shortcut("akaom")
#ifdef set_category // removed in VLC 4
    set_category(CAT_INPUT)
#endif
    set_subcategory(SUBCAT_INPUT_DEMUX)
    set_callbacks(Open, Close)
#ifdef set_category // VLC 3: the last argument is "advanced"
    add_integer_with_range("openakao-tempo", 0, -128, 127, TEMPO_TEXT, TEMPO_LONGTEXT, true)
    add_integer_with_range("openakao-pitch", 0, -128, 127, PITCH_TEXT, PITCH_LONGTEXT, true)
#else
    add_integer_with_range("openakao-tempo", 0, -128, 127, TEMPO_TEXT, TEMPO_LONGTEXT)
    add_integer_with_range("openakao-pitch", 0, -128, 127, PITCH_TEXT, PITCH_LONGTEXT)
#endif
    // "Save Metadata" of the media information
    add_submodule()
    set_capability("meta writer", 60)
#ifdef set_callback // VLC 4
    set_callback(WriteMeta)
#else
    set_callbacks(WriteMeta, NULL)
#endif
vlc_module_end()

static const struct {
    vlc_meta_type_t type;
    const char *tag;
} meta_tags[] = {
    { vlc_meta_Title,       "title"     },
    { vlc_meta_Artist,      "artist"    },
    { vlc_meta_Album,       "game"      },
    { vlc_meta_Date,        "year"      },
    { vlc_meta_Genre,       "genre"     },
    { vlc_meta_Copyright,   "copyright" },
    { vlc_meta_Description, "comment"   },
    { vlc_meta_TrackNumber, "track"     },
    { vlc_meta_EncodedBy,   "psfby"     },
};

static int Open(vlc_object_t *obj)
{
    demux_t *demux = (demux_t *)obj;

    const uint8_t *peek = NULL;
    if (vlc_stream_Peek(demux->s, &peek, 4) < 4) {
        return VLC_EGENERIC;
    }

    // "AKM\0": music (the instruments, "AKI\0", are not playable)
    if (memcmp(peek, "AKM", 4) != 0) {
        return VLC_EGENERIC;
    }

    // OpenAKAO opens the file itself (with the files of its _lib tags)
    char *filepath = vlc_uri2path(demux->s->psz_url);

    if (filepath == NULL) {
        msg_Err(demux, "AKAO needs a local filepath");
        return VLC_EGENERIC;
    }

    const bool metadata_only = demux->b_preparsing;

    AKAO *akao = openakao_create();
    if (unlikely(akao == NULL)) {
        free(filepath);
        return VLC_ENOMEM;
    }

    // VLC paths are UTF-8
    if (!(metadata_only ? openakao_open_tags(akao, filepath) : openakao_open(akao, filepath))) {
        msg_Err(demux, "Cannot open AKAO file %s: %s", filepath, openakao_get_last_error(akao));
        openakao_destroy(akao);
        free(filepath);
        return VLC_EGENERIC;
    }

    free(filepath);

    if (!metadata_only) {
        const int tempo = (int)var_InheritInteger(demux, "openakao-tempo");
        const int pitch = (int)var_InheritInteger(demux, "openakao-pitch");
        if (tempo != 0 && !openakao_set_tempo(akao, tempo, 0)) {
            msg_Warn(demux, "Cannot change the tempo: %s", openakao_get_last_error(akao));
        }
        if (pitch != 0 && !openakao_set_pitch(akao, pitch, 0)) {
            msg_Warn(demux, "Cannot change the pitch: %s", openakao_get_last_error(akao));
        }
    }

    demux_sys_t *sys = malloc(sizeof(demux_sys_t));
    if (unlikely(sys == NULL)) {
        openakao_destroy(akao);
        return VLC_ENOMEM;
    }

    sys->handle = akao;
    sys->current_sample = 0;
    sys->channels = openakao_get_channel_count(akao);

    if (sys->channels <= 0 || sys->channels > MAX_CHANNELS) {
        msg_Err(demux, "Unsupported channel count %d", sys->channels);
        free(sys);
        openakao_destroy(akao);
        return VLC_EGENERIC;
    }

    es_format_t fmt;
    es_format_Init(&fmt, AUDIO_ES, VLC_CODEC_FL32);
    fmt.audio.i_rate              = openakao_get_sample_rate(akao);
    fmt.audio.i_channels          = sys->channels;
    fmt.audio.i_physical_channels = AOUT_CHANS_STEREO;
    fmt.audio.i_bitspersample     = 32;
    fmt.i_bitrate                 = fmt.audio.i_rate * fmt.audio.i_channels * fmt.audio.i_bitspersample;

    sys->duration = CLOCK_FREQ * openakao_get_sample_count(akao) / fmt.audio.i_rate;

    sys->es = es_out_Add(demux->out, &fmt);
    es_format_Clean(&fmt);

    if (sys->es == NULL) {
        free(sys);
        openakao_destroy(akao);
        return VLC_ENOMEM;
    }

    date_Init(&sys->pts, openakao_get_sample_rate(akao), 1);
    date_Set(&sys->pts, VLC_TICK_0);

    demux->p_sys      = sys;
    demux->pf_demux   = Demux;
    demux->pf_control = Control;

    msg_Info(demux, "OpenAKAO decoder initialized");

    return VLC_SUCCESS;
}

static int Demux(demux_t *demux)
{
    demux_sys_t *sys = demux->p_sys;

    const size_t bytes_per_sample = sizeof(float) * sys->channels;
    const size_t buffer_size = SAMPLES_PER_CHUNK * bytes_per_sample;

    block_t *block = block_Alloc(buffer_size);
    if (unlikely(block == NULL)) {
        return VLC_DEMUXER_EGENERIC;
    }

    int read_samples = openakao_decode(sys->handle, sys->pcm, SAMPLES_PER_CHUNK);

    if (read_samples == 0) {
        block_Release(block);
        return VLC_DEMUXER_EOF;
    }

    if (read_samples < 0) {
        msg_Err(demux, "Cannot play: %s", openakao_get_last_error(sys->handle));
        block_Release(block);
        return VLC_DEMUXER_EGENERIC;
    }

    sys->current_sample += (uint64_t)read_samples;

    // Highly Experimental mixes the voices at half scale: x2 (+6 dB) gives
    // the console's output level. x2 is exact in float (a shift).
    float *out = (float *)block->p_buffer;
    const unsigned count = (unsigned)read_samples * sys->channels;
    for (unsigned i = 0; i < count; i++) {
        out[i] = (float)sys->pcm[i] * (2.0f / 32768.0f);
    }

    if (date_Get(&sys->pts) >= VLC_TICK_0 + sys->duration) {
        block_Release(block);
        return VLC_DEMUXER_EOF;
    }

    block->i_buffer = (unsigned)read_samples * bytes_per_sample;

    block->i_pts = block->i_dts = date_Get(&sys->pts);
    block->i_length = date_Increment(&sys->pts, (unsigned)read_samples) - block->i_pts;

    es_out_SetPCR(demux->out, block->i_pts);
    es_out_Send(demux->out, sys->es, block);

    return VLC_DEMUXER_SUCCESS;
}

// The tags of the .akaom files are always UTF-8
static char *TagToUTF8(const char *value)
{
    if (value == NULL || *value == '\0') {
        return NULL;
    }

    char *converted = strdup(value);
    if (converted != NULL) {
        EnsureUTF8(converted); /* replaces invalid sequences */
    }
    return converted;
}

static void SetMeta(demux_t *demux, vlc_meta_t *meta, vlc_meta_type_t type, const char *tag)
{
    demux_sys_t *sys = demux->p_sys;
    char *value = TagToUTF8(openakao_get_tag(sys->handle, tag));
    if (value != NULL) {
        vlc_meta_Set(meta, type, value);
        free(value);
    }
}

static bool HasVlcField(const char *tag)
{
    for (size_t i = 0; i < ARRAY_SIZE(meta_tags); i++) {
        if (strcmp(tag, meta_tags[i].tag) == 0) {
            return true;
        }
    }
    return false;
}

static void SetExtraMeta(demux_t *demux, vlc_meta_t *meta)
{
    demux_sys_t *sys = demux->p_sys;
    const int count = openakao_get_tag_count(sys->handle);

    for (int i = 0; i < count; i++) {
        const char *tag = openakao_get_tag_name(sys->handle, i);
        if (tag == NULL || *tag == '\0' || HasVlcField(tag)) {
            continue;
        }
        char *name = TagToUTF8(tag);
        char *value = TagToUTF8(openakao_get_tag_value(sys->handle, i));
        if (name != NULL && value != NULL) {
#ifdef vlc_meta_SetExtra // VLC 4 name
            vlc_meta_SetExtra(meta, name, value);
#else
            vlc_meta_AddExtra(meta, name, value);
#endif
        }
        free(name);
        free(value);
    }
}

static int SeekToTime(demux_t *demux, vlc_tick_t target_time)
{
    demux_sys_t *sys = demux->p_sys;

    if (target_time < 0) {
        target_time = 0;
    }
    if (sys->duration > 0 && target_time > sys->duration) {
        target_time = sys->duration;
    }

    uint64_t sample_rate   = openakao_get_sample_rate(sys->handle);
    uint64_t target_sample = (uint64_t)target_time * sample_rate / CLOCK_FREQ;
    uint64_t samples_to_skip = 0;

    if (target_sample >= sys->current_sample) {
        samples_to_skip = target_sample - sys->current_sample;
    } else {
        if (!openakao_rewind(sys->handle)) {
            return VLC_EGENERIC;
        }
        sys->current_sample = 0;
        samples_to_skip = target_sample;
    }

    // openakao_decode(NULL) may skip less than asked: loop until done or until the end of the song (0)
    while (samples_to_skip > 0) {
        const unsigned int chunk = samples_to_skip > (1u << 30) ? (1u << 30) : (unsigned int)samples_to_skip;
        int skipped = openakao_decode(sys->handle, NULL, (int)chunk);
        if (skipped < 0) {
            return VLC_EGENERIC;
        }
        if (skipped == 0) {
            break;
        }
        sys->current_sample += (uint64_t)skipped;
        samples_to_skip -= (uint64_t)skipped;
    }

    // Position actually reached (earlier than the target if the song ended)
    if (sys->current_sample < target_sample) {
        target_time = (vlc_tick_t)(sys->current_sample * CLOCK_FREQ / sample_rate);
    }
    date_Set(&sys->pts, VLC_TICK_0 + target_time);
    es_out_SetPCR(demux->out, date_Get(&sys->pts));

    return VLC_SUCCESS;
}

static int Control(demux_t *demux, int query, va_list args)
{
    demux_sys_t *sys = demux->p_sys;

    switch (query) {
        case DEMUX_CAN_SEEK:
            *va_arg(args, bool *) = true;
            return VLC_SUCCESS;

        case DEMUX_GET_LENGTH:
            *va_arg(args, vlc_tick_t *) = sys->duration;
            return VLC_SUCCESS;

        case DEMUX_GET_TIME:
            *va_arg(args, vlc_tick_t *) = date_Get(&sys->pts) - VLC_TICK_0;
            return VLC_SUCCESS;

        case DEMUX_SET_TIME: {
            vlc_tick_t target_time = va_arg(args, vlc_tick_t);
            return SeekToTime(demux, target_time);
        }

        case DEMUX_GET_POSITION: {
            double *pos = va_arg(args, double *);
            if (sys->duration > 0) {
                *pos = (double)(date_Get(&sys->pts) - VLC_TICK_0) / (double)sys->duration;
            } else {
                *pos = 0.0;
            }
            return VLC_SUCCESS;
        }

        case DEMUX_SET_POSITION: {
            double pos = va_arg(args, double);
            if (sys->duration <= 0) {
                return VLC_EGENERIC;
            }
            vlc_tick_t target_time = (vlc_tick_t)(pos * (double)sys->duration);
            return SeekToTime(demux, target_time);
        }

        case DEMUX_CAN_PAUSE:
        case DEMUX_CAN_CONTROL_PACE:
            *va_arg(args, bool *) = true;
            return VLC_SUCCESS;

        case DEMUX_SET_PAUSE_STATE:
            return VLC_SUCCESS;

        case DEMUX_GET_PTS_DELAY:
            *va_arg(args, vlc_tick_t *) = VLC_TICK_FROM_MS(var_InheritInteger(demux, "file-caching"));
            return VLC_SUCCESS;

        case DEMUX_GET_META: {
            vlc_meta_t *meta = va_arg(args, vlc_meta_t *);

            for (size_t i = 0; i < ARRAY_SIZE(meta_tags); i++) {
                SetMeta(demux, meta, meta_tags[i].type, meta_tags[i].tag);
            }
            SetExtraMeta(demux, meta);

            return VLC_SUCCESS;
        }
        default:
            return VLC_EGENERIC;
    }
}

static void Close(vlc_object_t *obj)
{
    demux_t *demux = (demux_t *)obj;
    demux_sys_t *sys = demux->p_sys;

    if (sys != NULL) {
        if (sys->handle != NULL) {
            openakao_close(sys->handle);
            openakao_destroy(sys->handle);
        }

        if (sys->es != NULL) {
            es_out_Del(demux->out, sys->es);
        }
        free(sys);
    }
}

// Writes the standard fields that changed (the others are kept as written)
static int WriteMeta(vlc_object_t *obj)
{
    meta_export_t *export = (meta_export_t *)obj;
    const char *path = export->psz_file;
    const char *extension = path != NULL ? strrchr(path, '.') : NULL;

    if (extension == NULL || !openakao_is_our_path(path, extension + 1)) {
        return VLC_EGENERIC;
    }

    AKAO *akao = openakao_create();
    if (unlikely(akao == NULL)) {
        return VLC_ENOMEM;
    }
    if (!openakao_open_tags(akao, path)) {
        msg_Err(obj, "Cannot open AKAO file %s: %s", path, openakao_get_last_error(akao));
        openakao_destroy(akao);
        return VLC_EGENERIC;
    }

    const char *names[ARRAY_SIZE(meta_tags)];
    const char *values[ARRAY_SIZE(meta_tags)];
    char *strings[ARRAY_SIZE(meta_tags)];
    int count = 0;

    for (size_t i = 0; i < ARRAY_SIZE(meta_tags); i++) {
        char *value = input_item_GetMeta(export->p_item, meta_tags[i].type);
        const char *new_value = value != NULL ? value : "";
        if (strcmp(new_value, openakao_get_tag(akao, meta_tags[i].tag)) == 0) {
            free(value);
            continue;
        }
        names[count] = meta_tags[i].tag;
        values[count] = new_value;
        strings[count] = value;
        count++;
    }

    int ret = VLC_SUCCESS;
    if (count > 0 && !openakao_write_tags(akao, path, names, values, count)) {
        msg_Err(obj, "Cannot write the tags of %s: %s", path, openakao_get_last_error(akao));
        ret = VLC_EGENERIC;
    }

    for (int i = 0; i < count; i++) {
        free(strings[i]);
    }
    openakao_destroy(akao);
    return ret;
}
