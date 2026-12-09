/* config.c - Lectura/escritura de la configuracion (GKeyFile) */
#include "config.h"

#include <gdk/gdk.h>
#include <string.h>

/* C4 .. C6, cromatica */
static const int NOTE_MIDI[NUM_NOTES] = {
    60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72,
    73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84
};

static const char *NOTE_NAMES[NUM_NOTES] = {
    "C4", "C#4", "D4", "D#4", "E4", "F4", "F#4", "G4", "G#4", "A4", "A#4", "B4", "C5",
    "C#5", "D5", "D#5", "E5", "F5", "F#5", "G5", "G#5", "A5", "A#5", "B5", "C6"
};

/* Distribucion tipo piano: dos filas de teclas del teclado QWERTY */
static const char *DEFAULT_KEYS[NUM_NOTES] = {
    "z", "s", "x", "d", "c", "v", "g", "b", "h", "n", "j", "m", "q",
    "2", "w", "3", "e", "r", "5", "t", "6", "y", "7", "u", "i"
};

void config_init_defaults(AppConfig *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->volume = 0.8;
    for (int i = 0; i < NUM_NOTES; i++) {
        cfg->midi[i] = NOTE_MIDI[i];
        g_strlcpy(cfg->names[i], NOTE_NAMES[i], sizeof(cfg->names[i]));
        cfg->keys[i] = gdk_keyval_from_name(DEFAULT_KEYS[i]);
    }
}

guint config_default_key(int index)
{
    if (index < 0 || index >= NUM_NOTES)
        return 0;
    return gdk_keyval_from_name(DEFAULT_KEYS[index]);
}

char *config_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "violin-virtual",
                            "violin.conf", NULL);
}

/* Convierte lo que haya en el archivo a un keyval de GDK */
static guint parse_key(const char *text)
{
    if (!text || !*text)
        return 0;

    guint kv = gdk_keyval_from_name(text);
    if (kv != GDK_KEY_VoidSymbol)
        return kv;

    if (strlen(text) == 1) {
        char lower = g_ascii_tolower(text[0]);
        kv = gdk_keyval_from_name((char[]){lower, '\0'});
        if (kv != GDK_KEY_VoidSymbol)
            return kv;
    }
    return 0;
}

gboolean config_load(AppConfig *cfg)
{
    config_init_defaults(cfg);

    char *path = config_path();
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        /* Primera ejecucion: dejamos un archivo con los valores por defecto */
        config_save(cfg);
        g_free(path);
        return FALSE;
    }

    GKeyFile *kf = g_key_file_new();
    GError *err = NULL;
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, &err)) {
        g_warning("No se pudo leer %s: %s", path, err ? err->message : "?");
        g_clear_error(&err);
        g_key_file_free(kf);
        g_free(path);
        return FALSE;
    }

    char *volstr = g_key_file_get_string(kf, "general", "volumen", NULL);
    if (volstr) {
        double vol = g_ascii_strtod(volstr, NULL);
        if (vol >= 0.0 && vol <= 1.0)
            cfg->volume = vol;
        g_free(volstr);
    }

    for (int i = 0; i < NUM_NOTES; i++) {
        char *val = g_key_file_get_string(kf, "teclas", NOTE_NAMES[i], NULL);
        if (val) {
            cfg->keys[i] = parse_key(val);
            g_free(val);
        }
    }

    g_key_file_free(kf);
    g_free(path);
    return TRUE;
}

gboolean config_save(const AppConfig *cfg)
{
    GKeyFile *kf = g_key_file_new();
    char *path = config_path();
    char *dir = g_path_get_dirname(path);

    char vol[32];
    g_ascii_formatd(vol, sizeof vol, "%.2f", cfg->volume);
    g_key_file_set_string(kf, "general", "volumen", vol);

    for (int i = 0; i < NUM_NOTES; i++) {
        const char *name = gdk_keyval_name(cfg->keys[i]);
        g_key_file_set_string(kf, "teclas", NOTE_NAMES[i], name ? name : "");
    }

    g_mkdir_with_parents(dir, 0755);
    gboolean ok = g_key_file_save_to_file(kf, path, NULL);

    g_key_file_free(kf);
    g_free(dir);
    g_free(path);
    return ok;
}

const char *keyval_display_name(guint keyval, char *buf, gsize buflen)
{
    if (!keyval)
        return "";

    const char *name = gdk_keyval_name(keyval);
    if (!name)
        return "";

    if (strlen(name) == 1) {
        g_snprintf(buf, buflen, "%c", g_ascii_toupper(name[0]));
        return buf;
    }

    struct { const char *name; const char *label; } map[] = {
        { "space", "Espacio" },   { "Return", "Enter" },
        { "KP_Enter", "Enter" },  { "comma", "," },
        { "period", "." },        { "slash", "/" },
        { "semicolon", ";" },     { "apostrophe", "'" },
        { "bracketleft", "[" },   { "bracketright", "]" },
        { "backslash", "\\" },    { "minus", "-" },
        { "equal", "=" },         { "grave", "`" },
        { "plus", "+" },          { "asterisk", "*" },
        { "Up", "\xE2\x86\x91" }, { "Down", "\xE2\x86\x93" },
        { "Left", "\xE2\x86\x90" }, { "Right", "\xE2\x86\x92" },
        { "Tab", "Tab" },         { "BackSpace", "Retroceso" },
    };

    for (gsize i = 0; i < G_N_ELEMENTS(map); i++) {
        if (strcmp(name, map[i].name) == 0) {
            g_strlcpy(buf, map[i].label, buflen);
            return buf;
        }
    }

    g_strlcpy(buf, name, buflen);
    if (buf[0])
        buf[0] = g_ascii_toupper(buf[0]);
    return buf;
}
