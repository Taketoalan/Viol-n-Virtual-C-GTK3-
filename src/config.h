/* config.h - Configuracion persistente del violin virtual */
#ifndef CONFIG_H
#define CONFIG_H

#include <glib.h>

#define NUM_NOTES 25
#define NOTE_FIRST_MIDI 60 /* C4 */
#define MAX_KEY_NAME 32

typedef struct {
    int    midi[NUM_NOTES];
    char   names[NUM_NOTES][8];
    guint  keys[NUM_NOTES]; /* 0 = sin asignar */
    double volume;          /* 0.0 .. 1.0 */
} AppConfig;

void        config_init_defaults(AppConfig *cfg);
gboolean    config_load(AppConfig *cfg);
gboolean    config_save(const AppConfig *cfg);
char       *config_path(void);
guint       config_default_key(int index);
const char *keyval_display_name(guint keyval, char *buf, gsize buflen);

#endif /* CONFIG_H */
