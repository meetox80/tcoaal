#include "sound.h"

#include <stdlib.h>

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "../third_party/stb_vorbis.c"

#define VOICES 6
#define MUSIC_SECONDS 2

typedef struct {
    short* pcm;
    int bytes;
    SDL_AudioSpec spec;
} Clip;

static SDL_AudioDeviceID g_device;
static Clip g_clips[SND_COUNT];
static SDL_AudioStream* g_voices[VOICES];
static int g_next, g_effects = 1, g_music_on;
static stb_vorbis* g_music;
static SDL_AudioStream* g_music_stream;
static SDL_AudioSpec g_music_spec;

void sound_open(const Look* l) {
    sound_close();
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    g_device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (!g_device) return;
    for (int i = 0; i < SND_COUNT; i++) {
        int channels, rate;
        if (!l->sounds[i].len) continue;
        int n = stb_vorbis_decode_memory(l->sounds[i].data, (int)l->sounds[i].len, &channels, &rate, &g_clips[i].pcm);
        if (n <= 0) continue;
        g_clips[i].bytes = n * channels * 2;
        g_clips[i].spec = (SDL_AudioSpec){SDL_AUDIO_S16, channels, rate};
    }
    int err;
    if (l->music.len) g_music = stb_vorbis_open_memory(l->music.data, (int)l->music.len, &err, NULL);
    if (g_music) {
        stb_vorbis_info info = stb_vorbis_get_info(g_music);
        g_music_spec = (SDL_AudioSpec){SDL_AUDIO_S16, info.channels, (int)info.sample_rate};
    }
}

static void stop_music(void) {
    SDL_DestroyAudioStream(g_music_stream);
    g_music_stream = NULL;
}

void sound_close(void) {
    if (!g_device) return;
    stop_music();
    if (g_music) stb_vorbis_close(g_music);
    g_music = NULL;
    for (int i = 0; i < VOICES; i++) {
        SDL_DestroyAudioStream(g_voices[i]);
        g_voices[i] = NULL;
    }
    for (int i = 0; i < SND_COUNT; i++) {
        free(g_clips[i].pcm);
        g_clips[i] = (Clip){0};
    }
    SDL_CloseAudioDevice(g_device);
    g_device = 0;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void sound_play(Sound s, float volume) {
    const Clip* c = &g_clips[s];
    if (!g_device || !g_effects || !c->pcm) return;
    SDL_AudioStream** v = &g_voices[g_next++ % VOICES];
    SDL_DestroyAudioStream(*v);
    *v = SDL_CreateAudioStream(&c->spec, &c->spec);
    if (!*v) return;
    SDL_SetAudioStreamGain(*v, volume);
    SDL_PutAudioStreamData(*v, c->pcm, c->bytes);
    SDL_FlushAudioStream(*v);
    SDL_BindAudioStream(g_device, *v);
}

void sound_effects(int on) { g_effects = on; }

void sound_music(int on) {
    g_music_on = on;
    if (!on) stop_music();
}

void sound_tick(void) {
    if (!g_device || !g_music || !g_music_on) return;
    if (!g_music_stream) {
        stb_vorbis_seek_start(g_music);
        g_music_stream = SDL_CreateAudioStream(&g_music_spec, &g_music_spec);
        if (!g_music_stream) return;
        SDL_SetAudioStreamGain(g_music_stream, 0.4f);
        SDL_BindAudioStream(g_device, g_music_stream);
    }
    int want = g_music_spec.freq * g_music_spec.channels * 2 * MUSIC_SECONDS;
    int rewinds = 0;
    while (SDL_GetAudioStreamQueued(g_music_stream) < want && rewinds < 2) {
        short pcm[8192];
        int n = stb_vorbis_get_samples_short_interleaved(g_music, g_music_spec.channels, pcm, 8192);
        if (n > 0) SDL_PutAudioStreamData(g_music_stream, pcm, n * g_music_spec.channels * 2);
        else {
            stb_vorbis_seek_start(g_music);
            rewinds++;
        }
    }
}
