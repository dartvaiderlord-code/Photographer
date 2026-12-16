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
    double scale = MIN(1., MIN(76./w, 54./h));
    g_autoptr(GdkPixbuf) small = gdk_pixbuf_scale_simple(image, MAX(1, round(w*scale)),
                                                        MAX(1, round(h*scale)), GDK_INTERP_BILINEAR);
    GtkWidget *widget = gtk_image_new_from_pixbuf(small);
    gtk_widget_set_size_request(widget, 76, 54);
    return widget;
}

static GdkRectangle workarea(void)
{
    GdkDisplay *display = gdk_display_get_default();
    GdkDevice *pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(display));
    int x, y;
    gdk_device_get_position(pointer, NULL, &x, &y);
    GdkRectangle area;
    gdk_monitor_get_workarea(gdk_display_get_monitor_at_point(display, x, y), &area);
    return area;
}

static void create_popup(const char *name, const char *title)
{
    popup = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_widget_set_name(popup, name);
    gtk_window_set_title(GTK_WINDOW(popup), title);
    gtk_window_set_accept_focus(GTK_WINDOW(popup), FALSE);
    gtk_window_set_type_hint(GTK_WINDOW(popup), GDK_WINDOW_TYPE_HINT_NOTIFICATION);
}

static void show_popup(GtkWidget *row, GdkRectangle area, guint duration)
{
    GtkWidget *dismiss = gtk_button_new_with_label("×");
    gtk_widget_set_name(dismiss, "dismiss");
    atk_object_set_name(gtk_widget_get_accessible(dismiss), "Закрыть");
    g_signal_connect(dismiss, "clicked", G_CALLBACK(close_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(row), dismiss, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(popup), row);
    gtk_widget_show_all(row);
    GtkRequisition size;
    gtk_widget_get_preferred_size(popup, NULL, &size);
    gtk_window_move(GTK_WINDOW(popup), area.x + area.width - size.width - 18,
                    area.y + area.height - size.height - 18);
    gtk_widget_show(popup);
    timer = g_timeout_add(duration, expire, NULL);
}

void preview_show(GdkPixbuf *result)
{
    preview_close();
    snapshot = g_object_ref(result);
    create_popup("snapshot", "Photographer Preview");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *open = gtk_button_new();
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *title = gtk_label_new("Снимок в буфере обмена");
    GtkWidget *link = gtk_label_new("Открыть редактор  →");
    gtk_widget_set_name(link, "edit-link");
    gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
    gtk_label_set_xalign(GTK_LABEL(link), 0);
    gtk_container_add(GTK_CONTAINER(text), title);
    gtk_container_add(GTK_CONTAINER(text), link);
    gtk_container_add(GTK_CONTAINER(body), thumbnail(result));
    gtk_container_add(GTK_CONTAINER(body), text);
    gtk_container_add(GTK_CONTAINER(open), body);
    gtk_container_add(GTK_CONTAINER(row), open);
    g_signal_connect(open, "clicked", G_CALLBACK(open_clicked), NULL);
    show_popup(row, workarea(), 6000);
}

void preview_text_close(void)
{
    if (!snapshot) preview_close();
}

void preview_text(const char *text)
{
    preview_text_close();
    if (!settings_show_ocr_popup() || !text || !*text || snapshot) return;
    GdkRectangle area = workarea();
    create_popup("ph-ocr-popup", "Photographer OCR");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(row), 4);
    int max_height = MIN(220, area.height/3);
    int max_width = MIN(380, area.width-100);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    GtkScrolledWindow *scroller = GTK_SCROLLED_WINDOW(scroll);
    gtk_scrolled_window_set_policy(scroller, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(scroller, TRUE);
    gtk_scrolled_window_set_propagate_natural_width(scroller, TRUE);
    gtk_scrolled_window_set_max_content_height(scroller, max_height);
    gtk_scrolled_window_set_max_content_width(scroller, max_width);

    // This is the exact string passed to the clipboard. Never interpret markup.
    GtkWidget *label = gtk_label_new(text);
    PangoAttrList *attrs = pango_attr_list_new();
    pango_attr_list_insert(attrs, pango_attr_insert_hyphens_new(FALSE));
    gtk_label_set_attributes(GTK_LABEL(label), attrs);
    pango_attr_list_unref(attrs);
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 36);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_set_margin_start(label, 10);
    gtk_widget_set_margin_top(label, 6);
    gtk_widget_set_margin_bottom(label, 6);
    gtk_container_add(GTK_CONTAINER(scroll), label);
    gtk_box_pack_start(GTK_BOX(row), scroll, TRUE, TRUE, 0);
    show_popup(row, area, 5000);
}
