/*
 * DeaDBeeF decoder plugin for the .akaom files (Final Fantasy VII and VIII), using OpenAKAO.
 *
 * The tracks to play are chosen per song with the field "akao tracks" (Track Properties >
 * Metadata): "all", or track numbers and ranges counted from 0 ("0, 3, 5-7"), or a mask ("0x2").
 * It is saved in the file as the tag _track_mask. The tracks of a song are shown in Properties.
 * At the song start, the field chooses the tracks as the game (FF8: the others not loaded);
 * changed during the playback, it mutes the tracks at once. The widget sets the tracks heard
 * over the field, without saving them.
 */

#define DDB_API_LEVEL 16
#include <deadbeef/deadbeef.h>

#include <openakao/openakao_c.h>

#include "akao_tracks.h"

#include <ctype.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SAMPLE_RATE 44100
#define CHANNELS 2
// Output in float: 32 bits per sample
#define FRAME_BYTES (4 * CHANNELS)
// Changes of "akao tracks" during the playback are checked every 0.1 s
#define TRACKS_CHECK_SAMPLES (SAMPLE_RATE / 10)

static DB_functions_t *deadbeef;
static DB_decoder_t plugin;
// Incremented at each configuration change (tempo, pitch), read by the playing songs
static atomic_int config_version;

typedef struct
{
    DB_fileinfo_t info;
    AKAO *akao;
    DB_playItem_t *it;
    int config_version;
    uint32_t song_tracks;
    uint32_t track_mask; // Loaded when the song started (0: all)
    uint32_t play_mask; // Heard, the others muted (0: all)
    int64_t pending_mask; // Track mask to apply at the next seek, -1: none
    int tracks_check;
    int64_t position; // In samples
} akao_info_t;

// Tags of the file that are not fields (durations, internal tags)
static bool is_reserved_tag(const char *name)
{
    return name[0] == '_' || !strcmp(name, "length") || !strcmp(name, "fade")
            || !strcmp(name, "utf8");
}

// File tag of a field (the field "album" is the tag "game")
static const char *tag_of_field(const char *field)
{
    return !strcmp(field, "album") ? "game" : field;
}

static const char *field_of_tag(const char *tag)
{
    return !strcmp(tag, "game") ? "album" : tag;
}

static int64_t tag_mask(AKAO *akao)
{
    const int64_t mask = parse_tracks(openakao_get_tag(akao, "_track_mask"));
    return mask < 0 ? 0 : mask;
}

// The fields and properties of a song, from its file
static void add_metadata(DB_playItem_t *it, AKAO *akao)
{
    const int count = openakao_get_tag_count(akao);
    for (int i = 0; i < count; i++) {
        const char *name = openakao_get_tag_name(akao, i);
        if (!is_reserved_tag(name)) {
            deadbeef->pl_add_meta(it, field_of_tag(name), openakao_get_tag_value(akao, i));
        }
    }
    char tracks[128];
    format_tracks((uint32_t)tag_mask(akao), tracks, sizeof(tracks));
    deadbeef->pl_replace_meta(it, TRACKS_FIELD, tracks);
    deadbeef->pl_replace_meta(it, ":FILETYPE", "AKAOM");
    const uint32_t song_tracks = openakao_get_song_tracks(akao);
    if (song_tracks != 0) {
        format_tracks(song_tracks, tracks, sizeof(tracks));
        deadbeef->pl_replace_meta(it, TRACKS_PROPERTY, tracks);
    }
}

static DB_fileinfo_t *akao_open(uint32_t hints)
{
    (void)hints;
    akao_info_t *info = calloc(1, sizeof(akao_info_t));
    if (info == NULL) {
        return NULL;
    }
    info->pending_mask = -1;
    return &info->info;
}

static void apply_config(akao_info_t *info)
{
    info->config_version = atomic_load(&config_version);
    openakao_set_tempo(info->akao, deadbeef->conf_get_int("openakao.tempo", 0), 0);
    openakao_set_pitch(info->akao, deadbeef->conf_get_int("openakao.pitch", 0), 0);
}

static int akao_init(DB_fileinfo_t *_info, DB_playItem_t *it)
{
    akao_info_t *info = (akao_info_t *)_info;
    char path[4096];
    char tracks[128];
    deadbeef->pl_lock();
    snprintf(path, sizeof(path), "%s", deadbeef->pl_find_meta(it, ":URI"));
    const char *field = find_tracks(deadbeef, it);
    snprintf(tracks, sizeof(tracks), "%s", field != NULL ? field : "");
    deadbeef->pl_unlock();

    info->akao = openakao_create();
    if (info->akao == NULL) {
        return -1;
    }
    // "Loop single": the looping songs never end
    const bool infinite = deadbeef->streamer_get_repeat() == DDB_REPEAT_SINGLE;
    if (!openakao_open_ext(info->akao, path, infinite, 170000, 10000)) {
        deadbeef->log_detailed(&plugin.plugin, 0, "openakao: %s: %s\n", path,
                               openakao_get_last_error(info->akao));
        return -1;
    }

    // The field replaces the tag (it can be changed without saving the file)
    const int64_t mask = parse_tracks(tracks);
    if (mask >= 0 && (uint32_t)mask != openakao_get_track_mask(info->akao)) {
        openakao_set_track_mask(info->akao, (uint32_t)mask);
    }
    info->track_mask = openakao_get_track_mask(info->akao);
    info->play_mask = info->track_mask;
    apply_config(info);

    const uint32_t song_tracks = openakao_get_song_tracks(info->akao);
    info->song_tracks = song_tracks;
    if (song_tracks != 0) {
        format_tracks(song_tracks, tracks, sizeof(tracks));
        deadbeef->pl_replace_meta(it, TRACKS_PROPERTY, tracks);
    }

    deadbeef->pl_item_ref(it);
    info->it = it;
    _info->plugin = &plugin;
    _info->fmt.bps = 32;
    _info->fmt.is_float = 1;
    _info->fmt.channels = CHANNELS;
    _info->fmt.samplerate = SAMPLE_RATE;
    _info->fmt.channelmask = DDB_SPEAKER_FRONT_LEFT | DDB_SPEAKER_FRONT_RIGHT;
    _info->readpos = 0;
    return 0;
}

static void akao_free(DB_fileinfo_t *_info)
{
    akao_info_t *info = (akao_info_t *)_info;
    if (info == NULL) {
        return;
    }
    if (info->akao != NULL) {
        openakao_destroy(info->akao);
    }
    if (info->it != NULL) {
        deadbeef->pl_item_unref(info->it);
    }
    free(info);
}

/*
 * A change of "akao tracks" during the playback: the tracks loaded when the song started are
 * muted at once, the others need a restart (a seek to the beginning of the song).
 */
static void check_tracks(akao_info_t *info)
{
    char tracks[128];
    deadbeef->pl_lock();
    const char *field = find_tracks(deadbeef, info->it);
    snprintf(tracks, sizeof(tracks), "%s", field != NULL ? field : "");
    deadbeef->pl_unlock();
    const int64_t mask = parse_tracks(tracks);
    if (mask < 0 || (uint32_t)mask == info->play_mask || info->pending_mask >= 0) {
        return;
    }
    const uint32_t all = info->song_tracks != 0 ? info->song_tracks : 0xFFFFFFFF;
    const uint32_t loaded = info->track_mask != 0 ? info->track_mask : all;
    const uint32_t heard = mask != 0 ? (uint32_t)mask : all;
    if ((heard & all & ~loaded) == 0) {
        if (openakao_set_muted_tracks(info->akao, all & ~heard)) {
            info->play_mask = (uint32_t)mask;
        }
        return;
    }
    DB_playItem_t *playing = deadbeef->streamer_get_playing_track_safe();
    if (playing == info->it) {
        info->pending_mask = mask;
        deadbeef->sendmessage(DB_EV_SEEK, 0, 0, 0);
    }
    if (playing != NULL) {
        deadbeef->pl_item_unref(playing);
    }
}

static int akao_read(DB_fileinfo_t *_info, char *bytes, int size)
{
    akao_info_t *info = (akao_info_t *)_info;
    if (info->config_version != atomic_load(&config_version)) {
        apply_config(info);
    }
    info->tracks_check -= size / FRAME_BYTES;
    if (info->tracks_check <= 0) {
        info->tracks_check = TRACKS_CHECK_SAMPLES;
        check_tracks(info);
    }
    /*
     * Highly Experimental mixes the voices at half scale: x2 (+6 dB) gives the console's output
     * level, as in the VLC plugin (exact in float).
     */
    float *out = (float *)bytes;
    const int frames = size / FRAME_BYTES;
    int samples = 0;
    while (samples < frames) {
        int16_t pcm[1024 * CHANNELS];
        const int wanted = frames - samples < 1024 ? frames - samples : 1024;
        const int decoded = openakao_decode(info->akao, pcm, wanted);
        if (decoded <= 0) {
            break;
        }
        for (int i = 0; i < decoded * CHANNELS; i++) {
            out[samples * CHANNELS + i] = (float)pcm[i] * (2.0f / 32768.0f);
        }
        samples += decoded;
        if (decoded < wanted) {
            break;
        }
    }
    if (samples == 0) {
        return 0;
    }
    info->position += samples;
    _info->readpos = (float)((double)info->position / SAMPLE_RATE);
    return samples * FRAME_BYTES;
}

static int akao_seek_sample(DB_fileinfo_t *_info, int sample)
{
    akao_info_t *info = (akao_info_t *)_info;
    if (sample < 0) {
        sample = 0;
    }
    if (info->pending_mask >= 0) {
        // Restarts the song
        if (openakao_set_track_mask(info->akao, (uint32_t)info->pending_mask)) {
            openakao_set_muted_tracks(info->akao, 0);
            info->track_mask = (uint32_t)info->pending_mask;
            info->play_mask = info->track_mask;
        }
        info->pending_mask = -1;
        info->position = 0;
    }
    if (sample < info->position) {
        if (!openakao_rewind(info->akao)) {
            return -1;
        }
        info->position = 0;
    }
    while (info->position < sample) {
        const int64_t left = sample - info->position;
        const int r = openakao_decode(info->akao, NULL,
                                      left > SAMPLE_RATE * 60 ? SAMPLE_RATE * 60 : (int)left);
        if (r <= 0) {
            break;
        }
        info->position += r;
    }
    _info->readpos = (float)((double)info->position / SAMPLE_RATE);
    return 0;
}

static int akao_seek(DB_fileinfo_t *_info, float seconds)
{
    return akao_seek_sample(_info, (int)(seconds * SAMPLE_RATE));
}

static DB_playItem_t *akao_insert(ddb_playlist_t *plt, DB_playItem_t *after, const char *fname)
{
    AKAO *akao = openakao_create();
    if (akao == NULL) {
        return NULL;
    }
    // Opened to know the tracks of the song, else for its tags only (instruments not found)
    if (!openakao_open(akao, fname) && !openakao_open_tags(akao, fname)) {
        deadbeef->log_detailed(&plugin.plugin, 0, "openakao: %s: %s\n", fname,
                               openakao_get_last_error(akao));
        openakao_destroy(akao);
        return NULL;
    }
    DB_playItem_t *it = deadbeef->pl_item_alloc_init(fname, plugin.plugin.id);
    add_metadata(it, akao);
    deadbeef->plt_set_item_duration(plt, it, (float)openakao_get_sample_count(akao) / SAMPLE_RATE);
    openakao_destroy(akao);
    after = deadbeef->plt_insert_item(plt, after, it);
    deadbeef->pl_item_unref(it);
    return after;
}

static int akao_read_metadata(DB_playItem_t *it)
{
    char path[4096];
    deadbeef->pl_lock();
    snprintf(path, sizeof(path), "%s", deadbeef->pl_find_meta(it, ":URI"));
    deadbeef->pl_unlock();
    AKAO *akao = openakao_create();
    if (akao == NULL) {
        return -1;
    }
    if (!openakao_open_tags(akao, path)) {
        openakao_destroy(akao);
        return -1;
    }
    // The fields of the file are read again, the others removed
    deadbeef->pl_lock();
    for (DB_metaInfo_t *m = deadbeef->pl_get_metadata_head(it); m != NULL;) {
        DB_metaInfo_t *next = m->next;
        if (m->key[0] != ':' && m->key[0] != '_' && m->key[0] != '!') {
            deadbeef->pl_delete_metadata(it, m);
        }
        m = next;
    }
    deadbeef->pl_unlock();
    add_metadata(it, akao);
    openakao_destroy(akao);
    return 0;
}

// Saves the fields that changed, added or removed (the other tags are kept as written)
static int akao_write_metadata(DB_playItem_t *it)
{
    char path[4096];
    deadbeef->pl_lock();
    snprintf(path, sizeof(path), "%s", deadbeef->pl_find_meta(it, ":URI"));
    deadbeef->pl_unlock();
    AKAO *akao = openakao_create();
    if (akao == NULL) {
        return -1;
    }
    if (!openakao_open_tags(akao, path)) {
        deadbeef->log_detailed(&plugin.plugin, 0, "openakao: %s: %s\n", path,
                               openakao_get_last_error(akao));
        openakao_destroy(akao);
        return -1;
    }

    // The fields, as tags
    int capacity = 16, count = 0;
    char **names = malloc(sizeof(char *) * (size_t)capacity);
    char **values = malloc(sizeof(char *) * (size_t)capacity);
    bool ok = names != NULL && values != NULL;
    int64_t mask = -1;
    deadbeef->pl_lock();
    for (DB_metaInfo_t *m = deadbeef->pl_get_metadata_head(it); ok && m != NULL; m = m->next) {
        if (m->key[0] == ':' || m->key[0] == '_' || m->key[0] == '!') {
            continue;
        }
        if (!strcmp(m->key, TRACKS_FIELD)) {
            mask = parse_tracks(m->value);
            if (mask < 0) {
                deadbeef->log_detailed(&plugin.plugin, 0,
                                       "openakao: %s: invalid \"" TRACKS_FIELD
                                       "\": %s, not saved\n",
                                       path, m->value);
            }
            continue;
        }
        if (is_reserved_tag(tag_of_field(m->key))) {
            continue;
        }
        if (count == capacity) {
            capacity *= 2;
            char **n = realloc(names, sizeof(char *) * (size_t)capacity);
            if (n != NULL) {
                names = n;
            }
            char **v = n != NULL ? realloc(values, sizeof(char *) * (size_t)capacity) : NULL;
            if (v == NULL) {
                ok = false;
                break;
            }
            values = v;
        }
        char *name = strdup(tag_of_field(m->key));
        char *value = strdup(m->value);
        if (name == NULL || value == NULL) {
            free(name);
            free(value);
            ok = false;
            break;
        }
        names[count] = name;
        values[count++] = value;
    }
    deadbeef->pl_unlock();

    // Changed and added tags, then the removed ones (value ""), then the track mask
    const char **tag_names = NULL, **tag_values = NULL;
    int changes = 0;
    const int tag_count = openakao_get_tag_count(akao);
    if (ok) {
        const size_t max = (size_t)count + (size_t)tag_count + 1;
        tag_names = malloc(sizeof(char *) * max);
        tag_values = malloc(sizeof(char *) * max);
        ok = tag_names != NULL && tag_values != NULL;
    }
    for (int i = 0; ok && i < count; i++) {
        if (strcmp(openakao_get_tag(akao, names[i]), values[i]) != 0) {
            tag_names[changes] = names[i];
            tag_values[changes++] = values[i];
        }
    }
    for (int i = 0; ok && i < tag_count; i++) {
        const char *name = openakao_get_tag_name(akao, i);
        bool kept = is_reserved_tag(name);
        for (int j = 0; !kept && j < count; j++) {
            kept = !strcasecmp(names[j], name);
        }
        if (!kept) {
            tag_names[changes] = name;
            tag_values[changes++] = "";
        }
    }
    char mask_text[16] = "";
    if (ok && mask >= 0 && mask != tag_mask(akao)) {
        if (mask != 0) {
            snprintf(mask_text, sizeof(mask_text), "0x%X", (unsigned)mask);
        }
        tag_names[changes] = "_track_mask";
        tag_values[changes++] = mask_text;
    }

    if (ok && changes > 0 && !openakao_write_tags(akao, path, tag_names, tag_values, changes)) {
        deadbeef->log_detailed(&plugin.plugin, 0, "openakao: %s: %s\n", path,
                               openakao_get_last_error(akao));
        ok = false;
    }

    free(tag_names);
    free(tag_values);
    for (int i = 0; i < count; i++) {
        free(names[i]);
        free(values[i]);
    }
    free(names);
    free(values);
    openakao_destroy(akao);
    return ok ? 0 : -1;
}

static int akao_message(uint32_t id, uintptr_t ctx, uint32_t p1, uint32_t p2)
{
    (void)ctx;
    (void)p1;
    (void)p2;
    if (id == DB_EV_CONFIGCHANGED) {
        atomic_fetch_add(&config_version, 1);
    }
    return 0;
}

static const char settings_dlg[] =
        "property \"Tempo (-128: half, 0: normal, 127: almost twice)\" spinbtn[-128,127,1] "
        "openakao.tempo 0;\n"
        "property \"Pitch (-128: an octave lower, 0: normal, 127: almost an octave higher)\" "
        "spinbtn[-128,127,1] openakao.pitch 0;\n";

static const char *exts[] = { "akaom", NULL };

static DB_decoder_t plugin = {
    .plugin.api_vmajor = 1,
    .plugin.api_vminor = DDB_API_LEVEL,
    .plugin.version_major = 1,
    .plugin.version_minor = 0,
    .plugin.type = DB_PLUGIN_DECODER,
    .plugin.id = "openakao",
    .plugin.name = "OpenAKAO player",
    .plugin.descr = "AKAO music (Final Fantasy VII and VIII), .akaom files, using OpenAKAO.\n"
                    "The tracks to play are chosen per song with the field \"akao tracks\" "
                    "(Track Properties): all, or track numbers and ranges from 0 (0, 3, 5-7).",
    .plugin.copyright = "OpenAKAO DeaDBeeF plugin\n"
                        "Licensed under the GNU General Public License v3\n",
    .plugin.configdialog = settings_dlg,
    .plugin.message = akao_message,
    .open = akao_open,
    .init = akao_init,
    .free = akao_free,
    .read = akao_read,
    .seek = akao_seek,
    .seek_sample = akao_seek_sample,
    .insert = akao_insert,
    .read_metadata = akao_read_metadata,
    .write_metadata = akao_write_metadata,
    .exts = exts,
};

#ifndef DDB_EXPORT
#  define DDB_EXPORT
#endif

DDB_EXPORT DB_plugin_t *ddb_openakao_load(DB_functions_t *api)
{
    deadbeef = api;
    return DB_PLUGIN(&plugin);
}
