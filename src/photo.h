#pragma once

#include <gtk/gtk.h>

#define VERSION "1.1.0"

typedef enum { LAST_MODE = -1, RECTANGLE, FREEHAND, WINDOW, FULLSCREEN, CANCEL } Mode;
typedef struct { double x, y; } Point;
typedef struct {
    unsigned long frame, client;
    GdkRectangle bounds;
    int inset_x, inset_y;
} Target;
typedef enum { PEN, MARKER, ARROW, CIRCLE, OCR, UNDO, REDO, COPY, SAVE, NEW } Icon;

void request_capture(Mode mode);
void quick_capture(void);
void capture_start(Mode mode);
void capture_finish(GdkPixbuf *result);
gboolean capture_active(void);
void capture_cancel(void);

gboolean hotkey_register(void);
void hotkey_unregister(void);
GArray *window_targets(void);
void window_activate(const Target *target);
GdkPixbuf *window_snapshot(const Target *target);

GdkRectangle selection_bounds(Point a, Point b, int width, int height);
void path_trace(cairo_t *cr, const GArray *points);
GdkPixbuf *selection_crop(GdkPixbuf *image, GdkRectangle bounds, const GArray *points);

void rounded_box(cairo_t *cr, double x, double y, double w, double h, double r);
void draw_mode(cairo_t *cr, Mode mode);
void draw_icon(cairo_t *cr, Icon icon);

GtkWidget *editor_create(GdkPixbuf *image);
void editor_open(GdkPixbuf *image);
void editor_notice(GtkWindow *window, const char *message);
void preview_show(GdkPixbuf *result);
gboolean preview_close(void);
