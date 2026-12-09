/* audio.h - Motor de audio del violin virtual */
#ifndef AUDIO_H
#define AUDIO_H

#include <glib.h>

typedef struct AudioEngine AudioEngine;

AudioEngine *audio_init(void);
void         audio_shutdown(AudioEngine *engine);

void audio_note_on(AudioEngine *engine, int midi, double velocity);
void audio_note_off(AudioEngine *engine, int midi);
void audio_all_off(AudioEngine *engine);
void         audio_set_volume(AudioEngine *engine, double volume);

unsigned int audio_rate(const AudioEngine *engine);
gboolean     audio_is_ok(const AudioEngine *engine);
const char *audio_error(const AudioEngine *engine);

#endif /* AUDIO_H */
