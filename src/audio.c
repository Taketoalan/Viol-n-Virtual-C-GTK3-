/* audio.c - Sintesis de cuerdas frotadas + salida ALSA
 *
 * Cada nota se sintetiza con dos osciladores de sierra ligeramente
 * desafinados, vibrato progresivo, ruido de arco, filtro paso bajo y
 * envolvente ADSR. Se agrega una reverb corta para dar sensacion de sala.
 */
#define _GNU_SOURCE
#include "audio.h"

#include <alsa/asoundlib.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_VOICES   24
#define REV_LEN      3000
#define TARGET_RATE  44100

enum { STAGE_IDLE = 0, STAGE_ATTACK, STAGE_SUSTAIN, STAGE_RELEASE };

typedef struct {
    gboolean active;
    int      midi;
    double   freq;
    double   phase1, phase2;
    double   vib_phase;
    double   env;
    double   age;
    double   lp;
    double   amp;
    double   pan_l, pan_r;
    int      stage;
    uint32_t rng;
} Voice;

struct AudioEngine {
    snd_pcm_t      *pcm;
    pthread_t       thread;
    pthread_mutex_t lock;
    gboolean        thread_started;
    gint            quit;
    gboolean        ok;
    char            error[512];
    unsigned int    rate;
    double          volume;

    Voice           voices[MAX_VOICES];
    uint32_t        rng;
    float           rev_l[REV_LEN];
    float           rev_r[REV_LEN];
    int             rev_pos;
};

static inline double saw(double phase)
{
    return 2.0 * phase - 1.0;
}

static inline double clamp_d(double x, double lo, double hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static void voice_start(AudioEngine *e, Voice *v, int midi, double velocity)
{
    v->active = TRUE;
    v->midi = midi;
    v->freq = 440.0 * pow(2.0, (midi - 69) / 12.0);
    v->phase1 = (e->rng & 0xFFFF) / 65536.0;
    v->phase2 = (e->rng & 0xFFFF) / 65536.0;
    v->vib_phase = 0.0;
    v->env = 0.0;
    v->age = 0.0;
    v->lp = 0.0;
    v->stage = STAGE_ATTACK;
    v->amp = 0.36 * (0.55 + 0.45 * clamp_d(velocity, 0.0, 1.0));
    v->rng = e->rng ^ (uint32_t)(midi * 2654435761u);
    if (v->rng == 0)
        v->rng = 0x1234567u;

    double pan = ((midi - 60) / 24.0) * 0.7 - 0.35;
    double a = (pan + 1.0) * M_PI / 4.0;
    v->pan_l = cos(a);
    v->pan_r = sin(a);
}

static void render(AudioEngine *e, int16_t *out, int frames)
{
    const double sr = (double)e->rate;
    const double dt = 1.0 / sr;
    const double master = 4.6 * e->volume;

    for (int f = 0; f < frames; f++) {
        double mix_l = 0.0, mix_r = 0.0;

        for (int i = 0; i < MAX_VOICES; i++) {
            Voice *v = &e->voices[i];
            if (!v->active)
                continue;

            switch (v->stage) {
            case STAGE_ATTACK:
                v->env += dt / 0.055;
                if (v->env >= 1.0) {
                    v->env = 1.0;
                    v->stage = STAGE_SUSTAIN;
                }
                break;
            case STAGE_SUSTAIN:
                v->env += (0.82 - v->env) * 0.00012;
                break;
            case STAGE_RELEASE:
                v->env *= 0.99955;
                if (v->env < 0.0008) {
                    v->active = FALSE;
                    v->stage = STAGE_IDLE;
                    continue;
                }
                break;
            default:
                continue;
            }

            v->age += dt;
            double vib = 0.0045 * fmin(1.0, v->age / 0.30);
            v->vib_phase += 2.0 * M_PI * 5.4 * dt;
            if (v->vib_phase > 2.0 * M_PI)
                v->vib_phase -= 2.0 * M_PI;
            double fm = 1.0 + vib * sin(v->vib_phase);

            double f1 = v->freq * fm;
            double f2 = v->freq * fm * 1.0018;

            v->phase1 += f1 * dt;
            if (v->phase1 >= 1.0) v->phase1 -= 1.0;
            v->phase2 += f2 * dt;
            if (v->phase2 >= 1.0) v->phase2 -= 1.0;

            double raw = 0.62 * saw(v->phase1) + 0.38 * saw(v->phase2);

            /* ruido de arco */
            v->rng ^= v->rng << 13;
            v->rng ^= v->rng >> 17;
            v->rng ^= v->rng << 5;
            double noise = ((double)(v->rng & 0xFFFFFF) / 8388608.0) - 1.0;
            raw += noise * 0.012 * (0.3 + v->env);

            /* filtro paso bajo de un polo */
            double fc = clamp_d(v->freq * 8.0, 350.0, 9000.0);
            double alpha = 1.0 - exp(-2.0 * M_PI * fc / sr);
            v->lp += alpha * (raw - v->lp);

            double s = v->lp * v->env * v->amp;
            mix_l += s * v->pan_l;
            mix_r += s * v->pan_r;
        }

        /* reverb: dos lineas de retardo con realimentacion */
        int rpos = (e->rev_pos + 137) % REV_LEN;
        double dl = e->rev_l[e->rev_pos];
        double dr = e->rev_r[rpos];
        e->rev_l[e->rev_pos] = (float)(mix_l + dl * 0.27);
        e->rev_r[e->rev_pos] = (float)(mix_r + dr * 0.27);
        e->rev_pos = (e->rev_pos + 1) % REV_LEN;

        mix_l += dl * 0.16;
        mix_r += dr * 0.16;

        double l = tanh(mix_l * master);
        double r = tanh(mix_r * master);

        out[f * 2]     = (int16_t)lrint(l * 32000.0);
        out[f * 2 + 1] = (int16_t)lrint(r * 32000.0);
    }
}

static void *audio_thread(void *arg)
{
    AudioEngine *e = arg;
    snd_pcm_uframes_t period = 512;
    snd_pcm_uframes_t buffer = 2048;

    snd_pcm_get_params(e->pcm, &buffer, &period);
    if (period < 64)
        period = 512;

    int16_t *buf = g_new(int16_t, period * 2);
    if (!buf)
        return NULL;

    while (!g_atomic_int_get(&e->quit)) {
        pthread_mutex_lock(&e->lock);
        render(e, buf, (int)period);
        pthread_mutex_unlock(&e->lock);

        int16_t *p = buf;
        snd_pcm_uframes_t left = period;
        int errors = 0;

        while (left > 0 && !g_atomic_int_get(&e->quit)) {
            snd_pcm_sframes_t n = snd_pcm_writei(e->pcm, p, left);
            if (n == -EPIPE) {
                snd_pcm_prepare(e->pcm);
                continue;
            } else if (n == -ESTRPIPE) {
                while (snd_pcm_resume(e->pcm) == -EAGAIN)
                    g_usleep(10000);
                snd_pcm_prepare(e->pcm);
                continue;
            } else if (n < 0) {
                if (++errors > 200) {
                    /* El dispositivo desaparecio: no seguir girando en vacio */
                    g_atomic_int_set(&e->quit, 1);
                    break;
                }
                g_usleep(2000);
                continue;
            }
            errors = 0;
            p += n * 2;
            left -= (snd_pcm_uframes_t)n;
        }
    }

    g_free(buf);
    return NULL;
}

AudioEngine *audio_init(void)
{
    AudioEngine *e = g_new0(AudioEngine, 1);
    if (!e)
        return NULL;

    pthread_mutex_init(&e->lock, NULL);
    e->rng = 0x9E3779B9u;
    e->rate = TARGET_RATE;
    e->volume = 0.8;
    for (int i = 0; i < MAX_VOICES; i++) {
        e->voices[i].active = FALSE;
        e->voices[i].stage = STAGE_IDLE;
    }

    int rc = snd_pcm_open(&e->pcm, "default", SND_PCM_STREAM_PLAYBACK, 0);
    if (rc < 0) {
        g_snprintf(e->error, sizeof(e->error),
                   "No se pudo abrir el dispositivo de audio: %s",
                   snd_strerror(rc));
        e->ok = FALSE;
        return e;
    }

    rc = snd_pcm_set_params(e->pcm, SND_PCM_FORMAT_S16_LE,
                            SND_PCM_ACCESS_RW_INTERLEAVED, 2,
                            TARGET_RATE, 1, 40000);
    if (rc < 0) {
        g_snprintf(e->error, sizeof(e->error),
                   "No se pudo configurar el audio: %s", snd_strerror(rc));
        snd_pcm_close(e->pcm);
        e->pcm = NULL;
        e->ok = FALSE;
        return e;
    }

    snd_pcm_hw_params_t *hw = NULL;
    unsigned int rate = TARGET_RATE;
    if (snd_pcm_hw_params_malloc(&hw) == 0 &&
        snd_pcm_hw_params_current(e->pcm, hw) == 0 &&
        snd_pcm_hw_params_get_rate(hw, &rate, NULL) == 0 && rate > 0) {
        e->rate = rate;
    }
    snd_pcm_hw_params_free(hw);

    snd_pcm_prepare(e->pcm);

    e->ok = TRUE;
    g_atomic_int_set(&e->quit, 0);
    if (pthread_create(&e->thread, NULL, audio_thread, e) == 0) {
        e->thread_started = TRUE;
    } else {
        g_snprintf(e->error, sizeof(e->error),
                   "No se pudo iniciar el hilo de audio.");
        e->ok = FALSE;
    }

    return e;
}

void audio_shutdown(AudioEngine *e)
{
    if (!e)
        return;

    if (e->thread_started) {
        g_atomic_int_set(&e->quit, 1);
        pthread_join(e->thread, NULL);
    }
    if (e->pcm) {
        snd_pcm_drop(e->pcm);
        snd_pcm_close(e->pcm);
    }
    pthread_mutex_destroy(&e->lock);
    g_free(e);
}

void audio_note_on(AudioEngine *e, int midi, double velocity)
{
    if (!e || !e->ok)
        return;

    if (g_getenv("VIOLIN_DEBUG"))
        g_printerr("[audio] note_on midi=%d\n", midi);

    pthread_mutex_lock(&e->lock);

    Voice *free_voice = NULL;
    Voice *steal = NULL;
    double lowest = 2.0;

    for (int i = 0; i < MAX_VOICES; i++) {
        Voice *v = &e->voices[i];
        if (v->active && v->midi == midi) {
            /* Reatacar la misma nota (p. ej. tras soltar) */
            voice_start(e, v, midi, velocity);
            pthread_mutex_unlock(&e->lock);
            return;
        }
        if (!v->active && !free_voice)
            free_voice = v;
        if (v->active && v->stage == STAGE_RELEASE && v->env < lowest) {
            lowest = v->env;
            steal = v;
        }
    }

    Voice *v = free_voice ? free_voice : steal;
    if (!v) {
        /* Todas sonando: tomamos la mas antigua */
        v = &e->voices[0];
    }
    voice_start(e, v, midi, velocity);

    pthread_mutex_unlock(&e->lock);
}

void audio_note_off(AudioEngine *e, int midi)
{
    if (!e || !e->ok)
        return;

    pthread_mutex_lock(&e->lock);
    for (int i = 0; i < MAX_VOICES; i++) {
        Voice *v = &e->voices[i];
        if (v->active && v->midi == midi && v->stage != STAGE_RELEASE)
            v->stage = STAGE_RELEASE;
    }
    pthread_mutex_unlock(&e->lock);
}

void audio_all_off(AudioEngine *e)
{
    if (!e || !e->ok)
        return;

    pthread_mutex_lock(&e->lock);
    for (int i = 0; i < MAX_VOICES; i++) {
        if (e->voices[i].active)
            e->voices[i].stage = STAGE_RELEASE;
    }
    pthread_mutex_unlock(&e->lock);
}

void audio_set_volume(AudioEngine *e, double volume)
{
    if (!e)
        return;
    pthread_mutex_lock(&e->lock);
    e->volume = clamp_d(volume, 0.0, 1.0);
    pthread_mutex_unlock(&e->lock);
}

gboolean audio_is_ok(const AudioEngine *e)
{
    return e && e->ok;
}

unsigned int audio_rate(const AudioEngine *e)
{
    return (e && e->rate) ? e->rate : TARGET_RATE;
}

const char *audio_error(const AudioEngine *e)
{
    return e ? e->error : "Sin motor de audio";
}
