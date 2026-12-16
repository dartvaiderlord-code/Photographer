#include "photo.h"
#include <math.h>

// This popup never takes keyboard focus. Ctrl+V goes to the previous client.
static GtkWidget *popup;
static guint timer;
static GdkPixbuf *snapshot;

gboolean preview_close(void)
{
    if (!popup) return FALSE;
    if (timer) g_source_remove(timer);
    timer = 0;
    gtk_widget_destroy(popup);
    popup = NULL;
    g_clear_object(&snapshot);
    return TRUE;
}

static gboolean expire(gpointer data)
{
    timer = 0;
    preview_close();
    return G_SOURCE_REMOVE;
}

static void open_clicked(GtkButton *button, gpointer data)
{
    g_autoptr(GdkPixbuf) image = g_steal_pointer(&snapshot);
    preview_close();
    editor_open(image);
}

static void close_clicked(GtkButton *button, gpointer data)
{
    preview_close();
}

static GtkWidget *thumbnail(GdkPixbuf *image)
{
    int w = gdk_pixbuf_get_width(image), h = gdk_pixbuf_get_height(image);
    double scale = MIN(1., MIN(86./w, 60./h));
    g_autoptr(GdkPixbuf) small = gdk_pixbuf_scale_simple(image, MAX(1, round(w*scale)),
                                                        MAX(1, round(h*scale)), GDK_INTERP_BILINEAR);
    GtkWidget *widget = gtk_image_new_from_pixbuf(small);
    gtk_widget_set_size_request(widget, 86, 60);
    return widget;
}

static void style_popup(void)
{
    static GtkCssProvider *css;
    if (css) return;
    css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "#snapshot { background: #1b1e28; border: 1px solid #515869; }"
        "#snapshot button { background: transparent; color: #eef4ff; border: none;"
        " padding: 11px; box-shadow: none; text-shadow: none; font-size: 15px; }"
        "#snapshot button:hover { background: #2a3244; }"
        "#snapshot #edit-link { font-size: 14px; color: #b2d3ff; }"
        "#snapshot #dismiss { color: #c1ccdc; font-size: 23px; min-width: 20px; }",
        -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

void preview_show(GdkPixbuf *result)
{
    style_popup();
    snapshot = g_object_ref(result);
    popup = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_widget_set_name(popup, "snapshot");
    gtk_window_set_title(GTK_WINDOW(popup), "Photographer Preview");
    gtk_window_set_accept_focus(GTK_WINDOW(popup), FALSE);
    gtk_window_set_type_hint(GTK_WINDOW(popup), GDK_WINDOW_TYPE_HINT_NOTIFICATION);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *open = gtk_button_new();
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *title = gtk_label_new("Снимок в буфере обмена");
    GtkWidget *link = gtk_label_new("Открыть редактор  →");
    GtkWidget *dismiss = gtk_button_new_with_label("×");
    gtk_widget_set_name(link, "edit-link");
    gtk_widget_set_name(dismiss, "dismiss");
    gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
    gtk_label_set_xalign(GTK_LABEL(link), 0);
    gtk_container_add(GTK_CONTAINER(text), title);
    gtk_container_add(GTK_CONTAINER(text), link);
    gtk_container_add(GTK_CONTAINER(body), thumbnail(result));
    gtk_container_add(GTK_CONTAINER(body), text);
    gtk_container_add(GTK_CONTAINER(open), body);
    gtk_container_add(GTK_CONTAINER(row), open);
    gtk_container_add(GTK_CONTAINER(row), dismiss);
    gtk_container_add(GTK_CONTAINER(popup), row);
    g_signal_connect(open, "clicked", G_CALLBACK(open_clicked), NULL);
    g_signal_connect(dismiss, "clicked", G_CALLBACK(close_clicked), NULL);
    gtk_widget_show_all(row);

    GdkDisplay *display = gdk_display_get_default();
    GdkDevice *pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(display));
    int x, y;
    gdk_device_get_position(pointer, NULL, &x, &y);
    GdkRectangle area;
    gdk_monitor_get_workarea(gdk_display_get_monitor_at_point(display, x, y), &area);
    GtkRequisition size;
    gtk_widget_get_preferred_size(popup, NULL, &size);
    gtk_window_move(GTK_WINDOW(popup), area.x + area.width - size.width - 18,
                    area.y + area.height - size.height - 18);
    gtk_widget_show(popup);
    timer = g_timeout_add(6000, expire, NULL);
}
