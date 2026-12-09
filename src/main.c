/* main.c - Violin virtual: interfaz GTK3, teclado configurable y dibujo */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>

#include "audio.h"
#include "config.h"

#define WHITE_KEYS 15
#define KB_MARGIN_X 16.0
#define KB_TOP 10.0
#define KB_BOTTOM 14.0

typedef struct {
    GtkWidget *window;
    GtkWidget *darea;
    GtkWidget *volume;
    GtkWidget *status;
    AppConfig  cfg;
    AudioEngine *audio;
    gboolean   keyheld[NUM_NOTES];
    int        mouse_note;
    double     anim;
    gboolean   was_active;
    gboolean   shutting_down;
} App;

typedef struct { int x, y, w, h; } Rect;

/* ------------------------------------------------------------------ */
/* Utilidades de dibujo                                               */
/* ------------------------------------------------------------------ */

static gboolean is_black_note(int i)
{
    int pc = (NOTE_FIRST_MIDI + i) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

static int white_index(int i)
{
    int c = 0;
    for (int k = 0; k < i; k++)
        if (!is_black_note(k))
            c++;
    return c;
}

static int keyboard_height(int h)
{
    int kh = (int)(h * 0.28);
    if (kh < 140) kh = 140;
    if (kh > 195) kh = 195;
    if (kh > h / 2) kh = h / 2;
    return kh;
}

static void key_rect(int i, int area_w, int area_h, Rect *r)
{
    int kh = keyboard_height(area_h);
    double usable = kh - KB_TOP - KB_BOTTOM;
    double ww = (area_w - 2.0 * KB_MARGIN_X) / (double)WHITE_KEYS;
    double x, y, w, h;

    if (is_black_note(i)) {
        w = ww * 0.62;
        x = KB_MARGIN_X + white_index(i) * ww - w * 0.5;
        y = area_h - kh + KB_TOP;
        h = usable * 0.60;
    } else {
        w = ww;
        x = KB_MARGIN_X + white_index(i) * ww;
        y = area_h - kh + KB_TOP;
        h = usable;
    }

    r->x = (int)lround(x);
    r->y = (int)lround(y);
    r->w = (int)lround(w);
    r->h = (int)lround(h);
}

static int hit_test(int x, int y, int area_w, int area_h)
{
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < NUM_NOTES; i++) {
            if ((pass == 0) != is_black_note(i))
                continue;
            Rect r;
            key_rect(i, area_w, area_h, &r);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
                return i;
        }
    }
    return -1;
}

static void rounded_rect(cairo_t *cr, double x, double y,
                         double w, double h, double r)
{
    if (r > w / 2.0) r = w / 2.0;
    if (r > h / 2.0) r = h / 2.0;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2.0, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2.0);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2.0, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3.0 * M_PI / 2.0);
    cairo_close_path(cr);
}

static void draw_label(cairo_t *cr, const char *text, double cx, double cy,
                       double size, gboolean bold,
                       double r, double g, double b, double a)
{
    if (!text || !*text)
        return;

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           bold ? CAIRO_FONT_WEIGHT_BOLD
                                : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);

    cairo_text_extents_t ext;
    cairo_text_extents(cr, text, &ext);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_move_to(cr, cx - ext.x_bearing - ext.width / 2.0,
                  cy - ext.y_bearing - ext.height / 2.0);
    cairo_show_text(cr, text);
}

static gboolean note_active(const App *app, int i)
{
    return app->keyheld[i] || app->mouse_note == i;
}

static gboolean any_active(const App *app)
{
    for (int i = 0; i < NUM_NOTES; i++)
        if (note_active(app, i))
            return TRUE;
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* Dibujo del violin                                                  */
/* ------------------------------------------------------------------ */

static void violin_body_path(cairo_t *cr)
{
    cairo_new_path(cr);
    cairo_move_to(cr, 0, 248);
    /* mitad derecha */
    cairo_curve_to(cr, 52, 248, 92, 272, 92, 305);
    cairo_curve_to(cr, 92, 330, 74, 345, 70, 356);
    cairo_curve_to(cr, 66, 366, 98, 376, 110, 398);
    cairo_curve_to(cr, 126, 428, 122, 462, 90, 482);
    cairo_curve_to(cr, 66, 497, 30, 508, 0, 508);
    /* mitad izquierda */
    cairo_curve_to(cr, -30, 508, -66, 497, -90, 482);
    cairo_curve_to(cr, -122, 462, -126, 428, -110, 398);
    cairo_curve_to(cr, -98, 376, -66, 366, -70, 356);
    cairo_curve_to(cr, -74, 345, -92, 330, -92, 305);
    cairo_curve_to(cr, -92, 272, -52, 248, 0, 248);
    cairo_close_path(cr);
}

static void draw_f_hole(cairo_t *cr, double x, double y, double dir)
{
    cairo_new_path(cr);
    cairo_move_to(cr, x, y - 27);
    cairo_curve_to(cr, x + dir * 12, y - 17, x + dir * 2, y - 6,
                   x + dir * 4, y + 4);
    cairo_curve_to(cr, x + dir * 6, y + 14, x + dir * 13, y + 21,
                   x + dir * 5, y + 29);
    cairo_set_line_width(cr, 5.5);
    cairo_stroke(cr);
}

static int string_for_note(int midi)
{
    if (midi < 62) return 0; /* G */
    if (midi < 69) return 1; /* D */
    if (midi < 76) return 2; /* A */
    return 3;                /* E */
}

static gboolean string_active(const App *app, int s)
{
    for (int i = 0; i < NUM_NOTES; i++) {
        if (note_active(app, i) &&
            string_for_note(app->cfg.midi[i]) == s)
            return TRUE;
    }
    return FALSE;
}

static void draw_violin(cairo_t *cr, App *app,
                        double bx, double by, double bw, double bh)
{
    gboolean playing = any_active(app);

    /* Escala para encajar el dibujo (300 x 560 unidades) */
    double s = fmin(bw * 0.50 / 260.0, bh * 0.96 / 560.0);
    double cx = bx + bw / 2.0;
    double top = by + (bh - 560.0 * s) / 2.0;

    cairo_save(cr);
    cairo_translate(cr, cx, top);
    cairo_scale(cr, s, s);

    /* Sombra */
    cairo_save(cr);
    cairo_translate(cr, 0, 514);
    cairo_scale(cr, 1.0, 0.12);
    cairo_arc(cr, 0, 0, 130, 0, 2 * M_PI);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
    cairo_fill(cr);
    cairo_restore(cr);

    /* Halo dorado al tocar */
    if (playing) {
        cairo_pattern_t *glow = cairo_pattern_create_radial(0, 390, 40,
                                                            0, 390, 260);
        cairo_pattern_add_color_stop_rgba(glow, 0, 1.0, 0.78, 0.35, 0.16);
        cairo_pattern_add_color_stop_rgba(glow, 1, 1.0, 0.78, 0.35, 0.0);
        cairo_set_source(cr, glow);
        cairo_arc(cr, 0, 390, 260, 0, 2 * M_PI);
        cairo_fill(cr);
        cairo_pattern_destroy(glow);
    }

    /* Cuerpo */
    cairo_pattern_t *wood = cairo_pattern_create_linear(-110, 250, 110, 510);
    cairo_pattern_add_color_stop_rgb(wood, 0.0, 0.78, 0.48, 0.20);
    cairo_pattern_add_color_stop_rgb(wood, 0.45, 0.60, 0.31, 0.10);
    cairo_pattern_add_color_stop_rgb(wood, 0.75, 0.50, 0.24, 0.07);
    cairo_pattern_add_color_stop_rgb(wood, 1.0, 0.36, 0.16, 0.04);

    violin_body_path(cr);
    cairo_set_source(cr, wood);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(wood);
    cairo_set_source_rgba(cr, 0.16, 0.07, 0.02, 1.0);
    cairo_set_line_width(cr, 3.5);
    cairo_stroke(cr);

    /* Filete (purfling) */
    cairo_save(cr);
    violin_body_path(cr);
    cairo_clip(cr);
    cairo_translate(cr, 0, 378);
    cairo_scale(cr, 0.94, 0.94);
    cairo_translate(cr, 0, -378);
    violin_body_path(cr);
    cairo_set_source_rgba(cr, 0.96, 0.80, 0.50, 0.30);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
    cairo_restore(cr);

    /* Oidos (f-holes) */
    cairo_set_source_rgba(cr, 0.09, 0.04, 0.01, 0.92);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    draw_f_hole(cr, 44, 384, 1);
    draw_f_hole(cr, -44, 384, -1);

    /* Mango */
    rounded_rect(cr, -18, 120, 36, 190, 8);
    cairo_set_source_rgba(cr, 0.56, 0.30, 0.11, 1.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.20, 0.09, 0.03, 1.0);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    /* Clavijero */
    cairo_new_path(cr);
    cairo_move_to(cr, -17, 58);
    cairo_line_to(cr, 17, 58);
    cairo_line_to(cr, 23, 152);
    cairo_line_to(cr, -23, 152);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.63, 0.35, 0.13, 1.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.20, 0.09, 0.03, 1.0);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    /* Voluta (scroll) */
    cairo_arc(cr, 0, 40, 25, 0, 2 * M_PI);
    cairo_set_source_rgba(cr, 0.70, 0.41, 0.16, 1.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.20, 0.09, 0.03, 1.0);
    cairo_set_line_width(cr, 2.2);
    cairo_stroke(cr);

    cairo_new_path(cr);
    cairo_arc(cr, 0, 42, 16, -M_PI * 0.65, M_PI * 0.45);
    cairo_arc(cr, 2, 40, 9.5, M_PI * 0.45, M_PI * 1.55);
    cairo_arc(cr, -1, 43, 4.5, M_PI * 1.55, M_PI * 2.55);
    cairo_set_source_rgba(cr, 0.25, 0.11, 0.04, 0.9);
    cairo_set_line_width(cr, 2.4);
    cairo_stroke(cr);

    /* Clavijas */
    for (int i = 0; i < 4; i++) {
        double y = 74 + i * 20;
        double side = (i % 2 == 0) ? -1.0 : 1.0;
        cairo_set_source_rgba(cr, 0.18, 0.10, 0.05, 1.0);
        cairo_set_line_width(cr, 3.2);
        cairo_move_to(cr, side * 15, y);
        cairo_line_to(cr, side * 33, y + (side < 0 ? 2 : -2));
        cairo_stroke(cr);
        cairo_arc(cr, side * 35, y + (side < 0 ? 2 : -2), 4.2, 0, 2 * M_PI);
        cairo_fill(cr);
    }

    /* Diapason */
    cairo_new_path(cr);
    cairo_move_to(cr, -16, 128);
    cairo_line_to(cr, 16, 128);
    cairo_line_to(cr, 24, 342);
    cairo_line_to(cr, -24, 342);
    cairo_close_path(cr);
    cairo_pattern_t *board = cairo_pattern_create_linear(-24, 128, 24, 342);
    cairo_pattern_add_color_stop_rgb(board, 0, 0.13, 0.10, 0.08);
    cairo_pattern_add_color_stop_rgb(board, 1, 0.05, 0.04, 0.03);
    cairo_set_source(cr, board);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(board);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.85);
    cairo_set_line_width(cr, 1.6);
    cairo_stroke(cr);

    /* Ceja (nut) */
    cairo_set_source_rgba(cr, 0.90, 0.82, 0.64, 0.95);
    cairo_rectangle(cr, -17, 127, 34, 5);
    cairo_fill(cr);

    /* Puente */
    rounded_rect(cr, -32, 441, 64, 8, 3);
    cairo_set_source_rgba(cr, 0.88, 0.72, 0.46, 1.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.30, 0.18, 0.07, 1.0);
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);
    cairo_set_source_rgba(cr, 0.80, 0.63, 0.38, 1.0);
    cairo_rectangle(cr, -27, 449, 9, 8);
    cairo_rectangle(cr, 18, 449, 9, 8);
    cairo_fill(cr);

    /* Cordal */
    cairo_new_path(cr);
    cairo_move_to(cr, -9, 456);
    cairo_line_to(cr, 9, 456);
    cairo_line_to(cr, 19, 498);
    cairo_line_to(cr, -19, 498);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.10, 0.07, 0.05, 1.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.35, 0.22, 0.10, 1.0);
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);
    cairo_arc(cr, 0, 505, 6, 0, 2 * M_PI);
    cairo_set_source_rgba(cr, 0.78, 0.62, 0.34, 1.0);
    cairo_fill(cr);

    /* Cuerdas, con vibracion cuando la nota esta activa */
    double top_x[4]    = { -12.0, -4.0, 4.0, 12.0 };
    double bridge_x[4] = { -21.0, -7.0, 7.0, 21.0 };
    double tail_x[4]   = { -10.0, -3.5, 3.5, 10.0 };
    double widths[4]   = { 1.7, 1.4, 1.2, 1.0 };

    for (int i = 0; i < 4; i++) {
        gboolean act = string_active(app, i);
        double off = act ? 2.6 * sin(app->anim * 46.0 + i * 1.7) : 0.0;

        cairo_new_path(cr);
        cairo_move_to(cr, top_x[i], 130);
        cairo_curve_to(cr, top_x[i] + off * 0.4, 250,
                       bridge_x[i] + off, 380, bridge_x[i], 444);
        cairo_curve_to(cr, bridge_x[i], 456, tail_x[i], 466, tail_x[i], 476);
        if (act) {
            cairo_set_source_rgba(cr, 1.0, 0.93, 0.72, 0.95);
        } else {
            cairo_set_source_rgba(cr, 0.82, 0.85, 0.88, 0.65);
        }
        cairo_set_line_width(cr, widths[i]);
        cairo_stroke(cr);
    }

    cairo_restore(cr);
}

/* ------------------------------------------------------------------ */
/* Dibujo del teclado                                                 */
/* ------------------------------------------------------------------ */

static void draw_keyboard(cairo_t *cr, App *app, int w, int h)
{
    int kh = keyboard_height(h);
    int ky = h - kh;

    /* Panel */
    cairo_pattern_t *panel = cairo_pattern_create_linear(0, ky, 0, h);
    cairo_pattern_add_color_stop_rgba(panel, 0, 0.10, 0.07, 0.05, 0.92);
    cairo_pattern_add_color_stop_rgba(panel, 1, 0.04, 0.03, 0.02, 0.98);
    cairo_set_source(cr, panel);
    cairo_rectangle(cr, 0, ky, w, kh);
    cairo_fill(cr);
    cairo_pattern_destroy(panel);

    cairo_set_source_rgba(cr, 0.85, 0.62, 0.30, 0.35);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, 0, ky + 0.5);
    cairo_line_to(cr, w, ky + 0.5);
    cairo_stroke(cr);

    /* Teclas blancas */
    for (int i = 0; i < NUM_NOTES; i++) {
        if (is_black_note(i))
            continue;

        Rect r;
        key_rect(i, w, h, &r);
        gboolean on = note_active(app, i);

        cairo_pattern_t *g = cairo_pattern_create_linear(0, r.y, 0, r.y + r.h);
        if (on) {
            cairo_pattern_add_color_stop_rgb(g, 0, 1.00, 0.85, 0.48);
            cairo_pattern_add_color_stop_rgb(g, 1, 0.88, 0.63, 0.16);
        } else {
            cairo_pattern_add_color_stop_rgb(g, 0, 0.97, 0.94, 0.88);
            cairo_pattern_add_color_stop_rgb(g, 1, 0.83, 0.79, 0.71);
        }
        rounded_rect(cr, r.x + 1, r.y, r.w - 2, r.h, 6);
        cairo_set_source(cr, g);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(g);
        cairo_set_source_rgba(cr, on ? 0.55 : 0.52, 0.44, 0.33, 0.9);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);

        char buf[64];
        const char *key = keyval_display_name(app->cfg.keys[i], buf, sizeof buf);
        double ks = fmin(21.0, r.w * 0.46);
        draw_label(cr, key, r.x + r.w / 2.0, r.y + r.h * 0.67,
                   ks, TRUE, 0.23, 0.15, 0.08, 0.92);
        draw_label(cr, app->cfg.names[i], r.x + r.w / 2.0, r.y + r.h - 14,
                   10.0, FALSE, 0.42, 0.34, 0.25, 0.9);
    }

    /* Teclas negras */
    for (int i = 0; i < NUM_NOTES; i++) {
        if (!is_black_note(i))
            continue;

        Rect r;
        key_rect(i, w, h, &r);
        gboolean on = note_active(app, i);

        cairo_pattern_t *g = cairo_pattern_create_linear(0, r.y, 0, r.y + r.h);
        if (on) {
            cairo_pattern_add_color_stop_rgb(g, 0, 1.00, 0.80, 0.35);
            cairo_pattern_add_color_stop_rgb(g, 1, 0.62, 0.38, 0.05);
        } else {
            cairo_pattern_add_color_stop_rgb(g, 0, 0.22, 0.21, 0.20);
            cairo_pattern_add_color_stop_rgb(g, 1, 0.05, 0.05, 0.05);
        }
        rounded_rect(cr, r.x, r.y, r.w, r.h, 4);
        cairo_set_source(cr, g);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(g);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.9);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);

        char buf[64];
        const char *key = keyval_display_name(app->cfg.keys[i], buf, sizeof buf);
        draw_label(cr, key, r.x + r.w / 2.0, r.y + r.h - 16,
                   12.0, TRUE, on ? 0.15 : 0.92,
                   on ? 0.10 : 0.90, on ? 0.02 : 0.86, 0.95);
    }
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    App *app = data;
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);
    int kh = keyboard_height(h);

    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(bg, 0.0, 0.11, 0.085, 0.06);
    cairo_pattern_add_color_stop_rgb(bg, 0.55, 0.075, 0.055, 0.04);
    cairo_pattern_add_color_stop_rgb(bg, 1.0, 0.035, 0.028, 0.022);
    cairo_set_source(cr, bg);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_fill(cr);
    cairo_pattern_destroy(bg);

    draw_violin(cr, app, 0, 0, w, h - kh - 4);
    draw_keyboard(cr, app, w, h);
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* Estado de las notas y eventos                                      */
/* ------------------------------------------------------------------ */

static void release_everything(App *app)
{
    for (int i = 0; i < NUM_NOTES; i++)
        app->keyheld[i] = FALSE;
    app->mouse_note = -1;
    audio_all_off(app->audio);
    gtk_widget_queue_draw(app->darea);
}

static void set_status(App *app)
{
    GtkStyleContext *sc = gtk_widget_get_style_context(app->status);
    gtk_style_context_remove_class(sc, "audio-ok");
    gtk_style_context_remove_class(sc, "audio-error");

    if (audio_is_ok(app->audio)) {
        char text[64];
        g_snprintf(text, sizeof text, "Audio listo · %u Hz",
                   audio_rate(app->audio));
        gtk_label_set_text(GTK_LABEL(app->status), text);
        gtk_style_context_add_class(sc, "audio-ok");
    } else {
        gtk_label_set_text(GTK_LABEL(app->status), "Audio no disponible");
        gtk_style_context_add_class(sc, "audio-error");
        gtk_widget_set_tooltip_text(app->status, audio_error(app->audio));
    }
}

static gboolean on_key_press(GtkWidget *widget, GdkEventKey *ev, gpointer data)
{
    App *app = data;
    (void)widget;

    if (ev->keyval == GDK_KEY_Escape)
        return FALSE;

    for (int i = 0; i < NUM_NOTES; i++) {
        if (app->cfg.keys[i] && app->cfg.keys[i] == ev->keyval) {
            if (g_getenv("VIOLIN_DEBUG"))
                g_printerr("[ui] key=%s (0x%x) -> nota %s (idx %d)\n",
                           gdk_keyval_name(ev->keyval), ev->keyval,
                           app->cfg.names[i], i);
            if (!app->keyheld[i]) {
                app->keyheld[i] = TRUE;
                audio_note_on(app->audio, app->cfg.midi[i], 0.9);
                gtk_widget_queue_draw(app->darea);
            }
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean on_key_release(GtkWidget *widget, GdkEventKey *ev, gpointer data)
{
    App *app = data;
    (void)widget;

    for (int i = 0; i < NUM_NOTES; i++) {
        if (app->cfg.keys[i] && app->cfg.keys[i] == ev->keyval) {
            app->keyheld[i] = FALSE;
            if (app->mouse_note != i)
                audio_note_off(app->audio, app->cfg.midi[i]);
            gtk_widget_queue_draw(app->darea);
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean on_focus_out(GtkWidget *widget, GdkEventFocus *ev, gpointer data)
{
    (void)widget;
    (void)ev;
    release_everything(data);
    return FALSE;
}

static gboolean on_button_press(GtkWidget *widget, GdkEventButton *ev, gpointer data)
{
    App *app = data;

    if (ev->button != 1)
        return FALSE;

    gtk_widget_grab_focus(widget);

    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);
    int idx = hit_test((int)ev->x, (int)ev->y, w, h);
    if (g_getenv("VIOLIN_DEBUG"))
        g_printerr("[ui] mouse press x=%.0f y=%.0f -> idx %d\n",
                   ev->x, ev->y, idx);
    if (idx < 0)
        return FALSE;

    if (app->mouse_note >= 0)
        return TRUE;
    if (!app->keyheld[idx])
        audio_note_on(app->audio, app->cfg.midi[idx], 0.95);

    app->mouse_note = idx;
    gtk_widget_queue_draw(widget);
    return TRUE;
}

static gboolean on_button_release(GtkWidget *widget, GdkEventButton *ev, gpointer data)
{
    App *app = data;

    if (ev->button != 1 || app->mouse_note < 0)
        return FALSE;

    int note = app->mouse_note;
    app->mouse_note = -1;
    if (!app->keyheld[note])
        audio_note_off(app->audio, app->cfg.midi[note]);

    gtk_widget_queue_draw(widget);
    return TRUE;
}

static gboolean on_tick(gpointer data)
{
    App *app = data;
    gboolean active = any_active(app);

    if (active || app->was_active) {
        app->anim += 0.033;
        gtk_widget_queue_draw(app->darea);
    }
    app->was_active = active;
    return G_SOURCE_CONTINUE;
}

/* ------------------------------------------------------------------ */
/* Dialogo de configuracion de teclas                                 */
/* ------------------------------------------------------------------ */

typedef struct {
    App      *app;
    GtkWidget *dialog;
    GtkWidget *entries[NUM_NOTES];
    guint      keys[NUM_NOTES];
} BindDialog;

#define RESPONSE_RESET 100

static void update_entry(BindDialog *bd, int i)
{
    char buf[64];
    gtk_entry_set_text(GTK_ENTRY(bd->entries[i]),
                       keyval_display_name(bd->keys[i], buf, sizeof buf));
}

static gboolean on_bind_key(GtkWidget *entry, GdkEventKey *ev, gpointer data)
{
    BindDialog *bd = data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(entry), "note-index"));

    if (ev->keyval == GDK_KEY_Escape || ev->keyval == GDK_KEY_Tab ||
        ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter)
        return FALSE;

    switch (ev->keyval) {
    case GDK_KEY_Shift_L: case GDK_KEY_Shift_R:
    case GDK_KEY_Control_L: case GDK_KEY_Control_R:
    case GDK_KEY_Alt_L: case GDK_KEY_Alt_R:
    case GDK_KEY_Meta_L: case GDK_KEY_Meta_R:
    case GDK_KEY_Super_L: case GDK_KEY_Super_R:
    case GDK_KEY_Caps_Lock:
        return TRUE;
    default:
        break;
    }

    if (ev->keyval == GDK_KEY_BackSpace || ev->keyval == GDK_KEY_Delete) {
        bd->keys[idx] = 0;
        gtk_entry_set_text(GTK_ENTRY(entry), "");
        return TRUE;
    }

    bd->keys[idx] = ev->keyval;
    update_entry(bd, idx);
    return TRUE;
}

static void reset_bindings(BindDialog *bd)
{
    for (int i = 0; i < NUM_NOTES; i++) {
        bd->keys[i] = config_default_key(i);
        update_entry(bd, i);
    }
}

static gboolean check_duplicates(BindDialog *bd, int *a, int *b)
{
    for (int i = 0; i < NUM_NOTES; i++) {
        if (!bd->keys[i])
            continue;
        for (int j = i + 1; j < NUM_NOTES; j++) {
            if (bd->keys[i] == bd->keys[j]) {
                *a = i;
                *b = j;
                return FALSE;
            }
        }
    }
    return TRUE;
}

static void show_duplicate_error(BindDialog *bd, int a, int b)
{
    char kb[64], msg[256];
    keyval_display_name(bd->keys[a], kb, sizeof kb);
    g_snprintf(msg, sizeof msg,
               "La tecla «%s» ya esta asignada a %s y a %s.\n"
               "Cada tecla solo puede tocar una nota.",
               kb, bd->app->cfg.names[a], bd->app->cfg.names[b]);

    GtkWidget *md = gtk_message_dialog_new(GTK_WINDOW(bd->dialog),
                                           GTK_DIALOG_MODAL |
                                           GTK_DIALOG_DESTROY_WITH_PARENT,
                                           GTK_MESSAGE_ERROR,
                                           GTK_BUTTONS_CLOSE,
                                           "%s", msg);
    gtk_dialog_run(GTK_DIALOG(md));
    gtk_widget_destroy(md);
}

static void on_configure(GtkWidget *widget, gpointer data)
{
    App *app = data;
    (void)widget;

    release_everything(app);

    BindDialog *bd = g_new0(BindDialog, 1);
    bd->app = app;
    memcpy(bd->keys, app->cfg.keys, sizeof bd->keys);

    GtkWidget *dialog = gtk_dialog_new_with_buttons(
        "Configurar teclas", GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "Restablecer", RESPONSE_RESET,
        "Cancelar", GTK_RESPONSE_CANCEL,
        "Guardar", GTK_RESPONSE_OK,
        NULL);
    bd->dialog = dialog;
    gtk_window_set_default_size(GTK_WINDOW(dialog), 430, 540);

    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(vbox), 12);
    gtk_container_add(GTK_CONTAINER(content), vbox);

    GtkWidget *hint = gtk_label_new(
        "Hacé clic en un casillero y presioná la tecla que quieras asignar. "
        "Retroceso borra la asignación. Tab y Esc siguen funcionando de forma normal.");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0);
    gtk_box_pack_start(GTK_BOX(vbox), hint, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(scroll, -1, 380);
    gtk_box_pack_start(GTK_BOX(vbox), scroll, TRUE, TRUE, 0);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    gtk_container_set_border_width(GTK_CONTAINER(grid), 2);
    gtk_container_add(GTK_CONTAINER(scroll), grid);

    for (int i = 0; i < NUM_NOTES; i++) {
        GtkWidget *lbl = gtk_label_new(app->cfg.names[i]);
        gtk_label_set_xalign(GTK_LABEL(lbl), 1.0);
        gtk_widget_set_size_request(lbl, 52, -1);
        gtk_grid_attach(GTK_GRID(grid), lbl, 0, i, 1, 1);

        GtkWidget *entry = gtk_entry_new();
        gtk_entry_set_width_chars(GTK_ENTRY(entry), 10);
        gtk_entry_set_alignment(GTK_ENTRY(entry), 0.5);
        gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "sin asignar");
        gtk_widget_set_tooltip_text(entry,
            "Hacé clic y presioná la nueva tecla para esta nota");
        g_object_set_data(G_OBJECT(entry), "note-index", GINT_TO_POINTER(i));
        g_signal_connect(entry, "key-press-event",
                         G_CALLBACK(on_bind_key), bd);
        gtk_grid_attach(GTK_GRID(grid), entry, 1, i, 1, 1);
        bd->entries[i] = entry;
    }

    gtk_widget_show_all(dialog);

    gboolean done = FALSE;
    while (!done) {
        gint resp = gtk_dialog_run(GTK_DIALOG(dialog));

        switch (resp) {
        case GTK_RESPONSE_OK: {
            int a, b;
            if (!check_duplicates(bd, &a, &b)) {
                show_duplicate_error(bd, a, b);
                continue;
            }
            memcpy(app->cfg.keys, bd->keys, sizeof bd->keys);
            config_save(&app->cfg);
            gtk_widget_queue_draw(app->darea);
            done = TRUE;
            break;
        }
        case RESPONSE_RESET:
            reset_bindings(bd);
            gtk_widget_show_all(dialog);
            break;
        default:
            done = TRUE;
            break;
        }
    }

    if (!app->shutting_down)
        gtk_widget_destroy(dialog);
    g_free(bd);
    if (!app->shutting_down)
        gtk_widget_grab_focus(app->darea);
}

/* ------------------------------------------------------------------ */
/* Construccion de la ventana                                         */
/* ------------------------------------------------------------------ */

static void on_volume_changed(GtkRange *range, gpointer data)
{
    App *app = data;
    double v = gtk_range_get_value(range);
    app->cfg.volume = v;
    audio_set_volume(app->audio, v);
}

static void install_css(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider,
        "window { background-color: #17110c; }\n"
        "headerbar { background-image: none; background-color: #241a12;\n"
        "            color: #f3e6cd; border-bottom: 1px solid #3a2a1c; }\n"
        "headerbar button { color: #f3e6cd; }\n"
        "label { color: #e8d9bf; }\n"
        ".audio-ok { color: #a6d6a0; font-size: 0.92em; }\n"
        ".audio-error { color: #ff8f7a; font-size: 0.92em; }\n"
        ".hint { color: #9a8468; font-size: 0.9em; }\n"
        "button { background-image: none; background-color: #3a2a1c;\n"
        "         color: #f3e6cd; border: 1px solid #5a422a;\n"
        "         border-radius: 6px; padding: 6px 12px; }\n"
        "button:hover { background-color: #4a3622; }\n"
        "entry { background-color: #1c140e; color: #f3e6cd;\n"
        "        border: 1px solid #5a422a; border-radius: 4px;\n"
        "        padding: 3px 6px; }\n"
        "scale trough { background-color: #3a2a1c; border-radius: 4px; }\n"
        "scale highlight { background-color: #d99a3c; }\n"
        "scale slider { background-color: #f0d9ae; border: 1px solid #6b4a24; }\n",
        -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static void build_ui(App *app)
{
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    app->window = win;
    gtk_window_set_title(GTK_WINDOW(win), "Violín Virtual");
    gtk_window_set_default_size(GTK_WINDOW(win), 900, 640);
    gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER);
    g_signal_connect(win, "key-press-event", G_CALLBACK(on_key_press), app);
    g_signal_connect(win, "key-release-event", G_CALLBACK(on_key_release), app);
    g_signal_connect(win, "focus-out-event", G_CALLBACK(on_focus_out), app);

    GtkWidget *header = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(header), "Violín Virtual");
    gtk_header_bar_set_subtitle(GTK_HEADER_BAR(header),
                                "C · GTK3 · teclas configurables");
    gtk_window_set_titlebar(GTK_WINDOW(win), header);

    GtkWidget *config_btn = gtk_button_new_with_label("Configurar teclas");
    g_signal_connect(config_btn, "clicked", G_CALLBACK(on_configure), app);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), config_btn);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(win), outer);

    GtkWidget *darea = gtk_drawing_area_new();
    app->darea = darea;
    gtk_widget_set_can_focus(darea, TRUE);
    gtk_widget_add_events(darea,
                          GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    gtk_widget_set_size_request(darea, 560, 380);
    gtk_box_pack_start(GTK_BOX(outer), darea, TRUE, TRUE, 0);
    g_signal_connect(darea, "draw", G_CALLBACK(on_draw), app);
    g_signal_connect(darea, "button-press-event",
                     G_CALLBACK(on_button_press), app);
    g_signal_connect(darea, "button-release-event",
                     G_CALLBACK(on_button_release), app);

    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(controls), 12);
    gtk_box_pack_start(GTK_BOX(outer), controls, FALSE, FALSE, 0);

    GtkWidget *vol_label = gtk_label_new("Volumen");
    gtk_box_pack_start(GTK_BOX(controls), vol_label, FALSE, FALSE, 0);

    GtkWidget *scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,
                                                0.0, 1.0, 0.01);
    app->volume = scale;
    gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
    gtk_widget_set_size_request(scale, 180, -1);
    gtk_scale_set_value_pos(GTK_SCALE(scale), GTK_POS_RIGHT);
    gtk_range_set_value(GTK_RANGE(scale), app->cfg.volume);
    gtk_box_pack_start(GTK_BOX(controls), scale, FALSE, FALSE, 0);
    g_signal_connect(scale, "value-changed",
                     G_CALLBACK(on_volume_changed), app);

    GtkWidget *hint = gtk_label_new(
        "Tocá con el teclado o hacé clic en las teclas · Reasigná con «Configurar teclas»");
    gtk_style_context_add_class(gtk_widget_get_style_context(hint), "hint");
    gtk_box_pack_start(GTK_BOX(controls), hint, TRUE, TRUE, 0);
    gtk_label_set_ellipsize(GTK_LABEL(hint), PANGO_ELLIPSIZE_END);

    GtkWidget *status = gtk_label_new("");
    app->status = status;
    gtk_label_set_xalign(GTK_LABEL(status), 1.0);
    gtk_box_pack_end(GTK_BOX(controls), status, FALSE, FALSE, 0);
    set_status(app);

    gtk_widget_show_all(win);
    gtk_widget_grab_focus(darea);

    app->was_active = FALSE;
    g_timeout_add(33, on_tick, app);
}

static void show_audio_error(App *app)
{
    if (audio_is_ok(app->audio))
        return;

    GtkWidget *md = gtk_message_dialog_new(GTK_WINDOW(app->window),
                                           GTK_DIALOG_MODAL |
                                           GTK_DIALOG_DESTROY_WITH_PARENT,
                                           GTK_MESSAGE_WARNING,
                                           GTK_BUTTONS_CLOSE,
                                           "No se pudo iniciar el audio");
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(md),
        "%s\n\nLa interfaz va a funcionar igual, pero no se escuchará nada.",
        audio_error(app->audio));
    gtk_dialog_run(GTK_DIALOG(md));
    gtk_widget_destroy(md);
}

static void on_window_destroy(GtkWidget *widget, gpointer data)
{
    App *app = data;
    (void)widget;
    app->shutting_down = TRUE;
    release_everything(app);
    config_save(&app->cfg);
    gtk_main_quit();
}

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);

    g_object_set(gtk_settings_get_default(),
                 "gtk-application-prefer-dark-theme", TRUE, NULL);

    install_css();

    App app;
    memset(&app, 0, sizeof app);
    app.mouse_note = -1;

    config_load(&app.cfg);
    app.audio = audio_init();
    if (app.audio)
        audio_set_volume(app.audio, app.cfg.volume);

    build_ui(&app);

    g_signal_connect(app.window, "destroy",
                     G_CALLBACK(on_window_destroy), &app);

    show_audio_error(&app);

    gtk_main();

    if (app.audio)
        audio_shutdown(app.audio);

    return 0;
}
