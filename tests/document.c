#include <gtk/gtk.h>

// A deterministic, bilingual X11 target for end-to-end screenshot/OCR tests.
static void line(cairo_t *cr, int y, const char *description, const char *text)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string(description);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    cairo_move_to(cr, 46, y);
    pango_cairo_show_layout(cr, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}

static gboolean draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    cairo_set_source_rgb(cr, .97, .98, 1);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, .18, .34, .57);
    line(cr, 30, "DejaVu Sans 21px", "Маршрут выходного дня");
    cairo_set_source_rgb(cr, .08, .14, .24);
    line(cr, 80, "DejaVu Sans Bold 39px", "Лесное озеро");
    line(cr, 137, "DejaVu Sans 29px", "Forest Lake");
    cairo_set_source_rgb(cr, .24, .33, .45);
    line(cr, 200, "DejaVu Sans 22px", "Начало прогулки в 10:30");
    return TRUE;
}

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);
    GtkWidget *target = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_title(GTK_WINDOW(target), "Test Document");
    gtk_window_move(GTK_WINDOW(target), 140, 180);
    gtk_window_resize(GTK_WINDOW(target), 640, 260);
    g_signal_connect(target, "draw", G_CALLBACK(draw), NULL);
    gtk_widget_show(target);
    gtk_main();
    return 0;
}
