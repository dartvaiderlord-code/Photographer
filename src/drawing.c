#include "photo.h"
#include <math.h>

void rounded_box(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x+w-r, y+r, r, -G_PI_2, 0);
    cairo_arc(cr, x+w-r, y+h-r, r, 0, G_PI_2);
    cairo_arc(cr, x+r, y+h-r, r, G_PI_2, G_PI);
    cairo_arc(cr, x+r, y+r, r, G_PI, 3*G_PI_2);
    cairo_close_path(cr);
}

static void line(cairo_t *cr, double x1, double y1, double x2, double y2)
{
    cairo_move_to(cr, x1, y1);
    cairo_line_to(cr, x2, y2);
}

static void style(cairo_t *cr)
{
    cairo_set_line_width(cr, 1.8);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
}

// Symbols occupy a 24 x 24 grid and inherit their foreground colour.
void draw_mode(cairo_t *cr, Mode mode)
{
    cairo_save(cr);
    style(cr);
    switch (mode) {
    case LAST_MODE:
    case RECTANGLE:
        cairo_set_dash(cr, (double[]){2.4, 3.2}, 2, 0);
        rounded_box(cr, 2.5, 5, 19, 14, 2);
        break;
    case FREEHAND:
        cairo_move_to(cr, 5, 16);
        cairo_curve_to(cr, -5, 6, 18, -1, 21, 8);
        cairo_curve_to(cr, 24, 17, 7, 21, 5, 16);
        cairo_curve_to(cr, 4, 12, 12, 13, 9, 18);
        cairo_curve_to(cr, 8, 20, 6, 21, 5, 22);
        break;
    case WINDOW:
        rounded_box(cr, 2.5, 4, 19, 16, 2.5);
        line(cr, 3, 9, 21, 9);
        line(cr, 6, 6.5, 7, 6.5);
        break;
    case FULLSCREEN:
        rounded_box(cr, 2, 4, 20, 13.5, 2);
        line(cr, 12, 18, 12, 21);
        line(cr, 8, 21, 16, 21);
        break;
    case OPTIONS:
        draw_icon(cr, SETTINGS);
        break;
    case CANCEL:
        line(cr, 6, 6, 18, 18);
        line(cr, 6, 18, 18, 6);
        break;
    }
    cairo_stroke(cr);
    cairo_restore(cr);
}

void draw_icon(cairo_t *cr, Icon icon)
{
    cairo_save(cr);
    style(cr);
    switch (icon) {
    case PEN:
        line(cr, 3, 21, 4.5, 15);
        cairo_line_to(cr, 16, 3.5);
        cairo_curve_to(cr, 18.5, 1, 23, 5.5, 20.5, 8);
        cairo_line_to(cr, 9, 19.5);
        cairo_close_path(cr);
        line(cr, 14, 5.5, 18.5, 10);
        break;
    case MARKER:
        line(cr, 6, 12, 15, 3);
        cairo_line_to(cr, 21, 9);
        cairo_line_to(cr, 12, 18);
        cairo_close_path(cr);
        line(cr, 7, 13, 3.5, 16.5);
        cairo_line_to(cr, 7.5, 20.5);
        cairo_line_to(cr, 11, 17);
        line(cr, 3, 21, 21, 21);
        break;
    case ARROW:
        line(cr, 4, 20, 20, 4);
        line(cr, 9, 4, 20, 4);
        cairo_line_to(cr, 20, 15);
        break;
    case CIRCLE:
        cairo_arc(cr, 12, 12, 9, 0, 2 * G_PI);
        break;
    case OCR:
        for (int i = 0; i < 4; i++) {
            line(cr, 3, 7, 3, 3);
            cairo_line_to(cr, 7, 3);
            cairo_translate(cr, 24, 0);
            cairo_rotate(cr, G_PI_2);
        }
        line(cr, 8, 8, 16, 8);
        line(cr, 12, 8, 12, 17);
        break;
    case REDO:
        cairo_translate(cr, 24, 0);
        cairo_scale(cr, -1, 1);
        G_GNUC_FALLTHROUGH;
    case UNDO:
        line(cr, 9, 4, 3, 10);
        cairo_line_to(cr, 9, 16);
        line(cr, 3, 10, 14, 10);
        cairo_curve_to(cr, 19, 10, 21, 13, 21, 19);
        break;
    case COPY:
        rounded_box(cr, 8, 8, 13, 13, 2.5);
        cairo_move_to(cr, 5, 16);
        cairo_curve_to(cr, 3, 16, 3, 15, 3, 13);
        cairo_line_to(cr, 3, 5.5);
        cairo_curve_to(cr, 3, 3.5, 4, 3, 5.5, 3);
        cairo_line_to(cr, 13, 3);
        cairo_curve_to(cr, 15, 3, 16, 3, 16, 5);
        break;
    case SAVE:
        line(cr, 12, 3, 12, 15);
        line(cr, 6, 10, 12, 16);
        cairo_line_to(cr, 18, 10);
        line(cr, 3, 16, 3, 19);
        cairo_line_to(cr, 3, 21);
        cairo_line_to(cr, 21, 21);
        cairo_line_to(cr, 21, 16);
        break;
    case SETTINGS:
        // A solid cog with eight flat-topped teeth and a transparent bore.
        cairo_translate(cr, 12, 12);
        cairo_new_sub_path(cr);
        for (int i = 0; i < 8; ++i) {
            cairo_line_to(cr, -2.35, -7.5);
            cairo_line_to(cr, -1.7, -10.5);
            cairo_line_to(cr, 1.7, -10.5);
            cairo_line_to(cr, 2.35, -7.5);
            cairo_rotate(cr, G_PI_4);
        }
        cairo_close_path(cr);
        cairo_new_sub_path(cr);
        cairo_arc_negative(cr, 0, 0, 3.8, 2 * G_PI, 0);
        cairo_fill(cr);
        break;
    case NEW:
        line(cr, 4, 12, 20, 12);
        line(cr, 12, 4, 12, 20);
        break;
    }
    cairo_stroke(cr);
    cairo_restore(cr);
}
