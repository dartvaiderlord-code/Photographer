#include "photo.h"
#include <math.h>

GdkRectangle selection_bounds(Point a, Point b, int width, int height)
{
    int left = CLAMP((int)floor(MIN(a.x, b.x)), 0, width);
    int top = CLAMP((int)floor(MIN(a.y, b.y)), 0, height);
    int right = CLAMP((int)ceil(MAX(a.x, b.x)), 0, width);
    int bottom = CLAMP((int)ceil(MAX(a.y, b.y)), 0, height);
    return (GdkRectangle){left, top, right - left, bottom - top};
}

void path_trace(cairo_t *cr, const GArray *points)
{
    for (guint i = 0; i < points->len; i++) {
        Point p = g_array_index(points, Point, i);
        if (i == 0) cairo_move_to(cr, p.x, p.y);
        else cairo_line_to(cr, p.x, p.y);
    }
}

GdkPixbuf *selection_crop(GdkPixbuf *image, GdkRectangle bounds, const GArray *points)
{
    GdkRectangle screen = {0, 0, gdk_pixbuf_get_width(image), gdk_pixbuf_get_height(image)};
    if (!gdk_rectangle_intersect(&bounds, &screen, &bounds)) return NULL;
    int w = bounds.width, h = bounds.height;
    if (!points) {
        // A subpixbuf would retain the entire desktop for the life of the clipboard.
        GdkPixbuf *copy = gdk_pixbuf_new(GDK_COLORSPACE_RGB, gdk_pixbuf_get_has_alpha(image), 8, w, h);
        gdk_pixbuf_copy_area(image, bounds.x, bounds.y, w, h, copy, 0, 0);
        return copy;
    }
    if (points->len < 3) return NULL;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surface);
    cairo_translate(cr, -bounds.x, -bounds.y);
    path_trace(cr, points);
    cairo_close_path(cr);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_clip(cr);
    double x1, y1, x2, y2;
    cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
    GdkPixbuf *result = NULL;
    if (x1 < x2 && y1 < y2) {
        GdkPixbuf *area = gdk_pixbuf_new_subpixbuf(image, bounds.x, bounds.y, w, h);
        gdk_cairo_set_source_pixbuf(cr, area, bounds.x, bounds.y);
        cairo_paint(cr);
        g_object_unref(area);
        result = gdk_pixbuf_get_from_surface(surface, 0, 0, w, h);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return result;
}
