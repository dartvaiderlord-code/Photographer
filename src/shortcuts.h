#pragma once

#include <gtk/gtk.h>

typedef enum {
    SC_CAPTURE, SC_RECTANGLE, SC_FREEHAND, SC_WINDOW, SC_SCREEN,
    SC_NEW, SC_COPY, SC_SAVE, SC_OCR, SC_SELECT_ALL, SC_UNDO, SC_REDO, SC_REDO_ALT,
    SC_PEN, SC_MARKER, SC_ARROW, SC_CIRCLE, SC_QUIT, SC_SETTINGS,
    SC_PICK_RECT, SC_PICK_FREE, SC_PICK_WINDOW, SC_PICK_SCREEN, SC_NEXT, SC_HIDE,
    SC_COUNT
} Shortcut;

void shortcuts_init(GKeyFile *file);
void shortcuts_save(GKeyFile *file);
void shortcuts_shutdown(void);
char *shortcuts_retry(void);
Shortcut shortcut_match(const GdkEventKey *event, gboolean capture);
const char *shortcut_title(Shortcut action);
char *shortcut_label(Shortcut action);
gboolean shortcut_unavailable(Shortcut action);
char *shortcut_assign(Shortcut action, const GdkEventKey *event);
char *shortcuts_reset(void);
void shortcuts_dialog(GtkButton *button, gpointer parent);
