#include "photo.h"
#include "text-layer.h"
#include <math.h>

typedef struct {
    Icon tool;
    GdkRGBA color;
    GArray *points;
} Stroke;

typedef struct {
    GtkWidget *window, *canvas, *status, *buttons[NEW+1], *color;
    GdkPixbuf *image;
    cairo_surface_t *surface;
    GPtrArray *strokes;
    guint applied;
    Stroke *drawing;
    Icon tool;
    GdkRGBA colors[CIRCLE+1];
    TextLayer *text;
    gboolean reading;
    int width, height;
    double zoom, x, y;
} Editor;

static void stroke_free(gpointer data)
{
    Stroke *s = data;
    g_array_unref(s->points);
    g_free(s);
}

static void editor_free(gpointer data)
{
    Editor *e = data;
    text_layer_free(e->text);
    g_object_unref(e->image);
    cairo_surface_destroy(e->surface);
    g_ptr_array_unref(e->strokes);
    g_free(e);
}

static void stroke_draw(cairo_t *cr, Stroke *stroke)
{
    GArray *points = stroke->points;
    Point a = g_array_index(points, Point, 0);
    Point b = g_array_index(points, Point, points->len-1);
    GdkRGBA color = stroke->color;
    gboolean marker = stroke->tool == MARKER;
    color.alpha = marker ? .46 : 1;
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_set_line_width(cr, marker ? 20 : 4);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (stroke->tool == CIRCLE) {
        cairo_arc(cr, a.x, a.y, hypot(b.x-a.x, b.y-a.y), 0, 2*G_PI);
    } else if (stroke->tool == ARROW) {
        double angle = atan2(b.y-a.y, b.x-a.x);
        double length = MIN(18., hypot(b.y-a.y, b.x-a.x)*.45);
        cairo_move_to(cr, a.x, a.y);
        cairo_line_to(cr, b.x, b.y);
        for (int i = -1; i <= 1; i+=2) {
            cairo_move_to(cr, b.x, b.y);
            cairo_line_to(cr, b.x-length*cos(angle+i*.50), b.y-length*sin(angle+i*.50));
        }
    } else {
        path_trace(cr, points);
        if (points->len == 1) cairo_line_to(cr, a.x, a.y);
    }
    cairo_stroke(cr);
}

static void render(Editor *e, cairo_t *cr, gboolean annotations)
{
    cairo_rectangle(cr, 0, 0, e->width, e->height);
    cairo_clip(cr);
    cairo_set_source_surface(cr, e->surface, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    if (!annotations) return;
    for (guint i = 0; i < e->applied; i++)
        stroke_draw(cr, g_ptr_array_index(e->strokes, i));
}

static GdkPixbuf *export_image(Editor *e)
{
    if (!e->applied) return g_object_ref(e->image);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, e->width, e->height);
    cairo_t *cr = cairo_create(surface);
    render(e, cr, TRUE);
    cairo_destroy(cr);
    GdkPixbuf *image = gdk_pixbuf_get_from_surface(surface, 0, 0, e->width, e->height);
    cairo_surface_destroy(surface);
    return image;
}

static gboolean preview(GtkWidget *widget, cairo_t *cr, Editor *e)
{
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);
    e->zoom = CLAMP(MIN((w-48.) / e->width, (h-48.) / e->height), .01, 1.);
    double pw = e->width * e->zoom, ph = e->height * e->zoom;
    e->x = floor((w-pw)*.5);
    e->y = floor((h-ph)*.5);
    cairo_set_source_rgb(cr, .066, .075, .103);
    cairo_paint(cr);
    cairo_translate(cr, e->x, e->y);
    cairo_rectangle(cr, -1, -1, pw+2, ph+2);
    cairo_set_source_rgb(cr, .29, .315, .375);
    cairo_fill(cr);
    if (gdk_pixbuf_get_has_alpha(e->image)) {
        cairo_rectangle(cr, 0, 0, pw, ph);
        cairo_clip(cr);
        cairo_set_source_rgb(cr, .16, .18, .22);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, .205, .225, .265);
        for (int y = 0; y < ph; y += 12)
            for (int x = y % 24; x < pw; x += 24)
                cairo_rectangle(cr, x, y, 12, 12);
        cairo_fill(cr);
    }
    cairo_scale(cr, e->zoom, e->zoom);
    render(e, cr, !e->reading);
    if (e->reading) text_layer_draw(e->text, cr, e->zoom);
    return TRUE;
}

static void update_history(Editor *e)
{
    gtk_widget_set_sensitive(e->buttons[UNDO], e->applied > 0);
    gtk_widget_set_sensitive(e->buttons[REDO], e->applied < e->strokes->len);
    gtk_label_set_text(GTK_LABEL(e->status), "Изменено");
    gtk_widget_queue_draw(e->canvas);
}

static Point image_point(Editor *e, double x, double y)
{
    return (Point){(x-e->x)/e->zoom, (y-e->y)/e->zoom};
}

static void add_point(Editor *e, double x, double y)
{
    Point p = image_point(e, x, y);
    if ((e->tool == CIRCLE || e->tool == ARROW) && e->drawing->points->len >= 2)
        g_array_set_size(e->drawing->points, 1);
    g_array_append_val(e->drawing->points, p);
    gtk_widget_queue_draw(e->canvas);
}

static gboolean begin_stroke(GtkWidget *widget, GdkEventButton *event, Editor *e)
{
    if (e->zoom <= 0) return FALSE;
    if (event->button == 3 && !e->drawing) {
        text_layer_menu(e->text, image_point(e, event->x, event->y), event, e->buttons[OCR]);
        return TRUE;
    }
    if (event->button != 1 || e->drawing || event->x < e->x || event->y < e->y ||
        event->x >= e->x + e->zoom * e->width || event->y >= e->y + e->zoom * e->height)
        return FALSE;
    if (e->reading) {
        text_layer_press(e->text, image_point(e, event->x, event->y));
        return TRUE;
    }
    g_ptr_array_set_size(e->strokes, e->applied);
    e->drawing = g_new0(Stroke, 1);
    e->drawing->tool = e->tool;
    e->drawing->color = e->colors[e->tool];
    e->drawing->points = g_array_new(FALSE, FALSE, sizeof(Point));
    g_ptr_array_add(e->strokes, e->drawing);
    e->applied++;
    add_point(e, event->x, event->y);
    update_history(e);
    return TRUE;
}

static gboolean move_stroke(GtkWidget *widget, GdkEventMotion *event, Editor *e)
{
    if (e->reading) text_layer_drag(e->text, image_point(e, event->x, event->y));
    if (e->drawing) add_point(e, event->x, event->y);
    return TRUE;
}

static gboolean end_stroke(GtkWidget *widget, GdkEventButton *event, Editor *e)
{
    if (e->reading && event->button == 1) {
        text_layer_drag(e->text, image_point(e, event->x, event->y));
        text_layer_release(e->text);
    }
    if (e->drawing && event->button == 1) {
        add_point(e, event->x, event->y);
        e->drawing = NULL;
    }
    return TRUE;
}

static void copy_image(Editor *e)
{
    g_autoptr(GdkPixbuf) image = export_image(e);
    gtk_clipboard_set_image(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), image);
    gtk_label_set_text(GTK_LABEL(e->status), "Скопировано в буфер");
}

static void save_image(Editor *e)
{
    GtkWidget *dialog = gtk_file_chooser_dialog_new("Сохранить снимок", GTK_WINDOW(e->window),
        GTK_FILE_CHOOSER_ACTION_SAVE, "Отмена", GTK_RESPONSE_CANCEL, "Сохранить",
        GTK_RESPONSE_ACCEPT, NULL);
    GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
    const char *pictures = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);
    if (!pictures || !g_file_test(pictures, G_FILE_TEST_IS_DIR)) pictures = g_get_home_dir();
    gtk_file_chooser_set_current_folder(chooser, pictures);
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char *name = g_date_time_format(now, "Снимок %Y-%m-%d %H-%M-%S.png");
    gtk_file_chooser_set_current_name(chooser, name);
    gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
    while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        g_autofree char *file = gtk_file_chooser_get_filename(chooser);
        if (!file) continue;
        size_t len = strlen(file);
        if (len < 4 || g_ascii_strcasecmp(file+len-4, ".png")) {
            g_autofree char *base = g_path_get_basename(file);
            g_autofree char *extended = g_strconcat(base, ".png", NULL);
            gtk_file_chooser_set_current_name(chooser, extended);
            // Confirm against the final path, including the extension.
            g_autofree char *full = g_strconcat(file, ".png", NULL);
            if (g_file_test(full, G_FILE_TEST_EXISTS)) continue;
            g_free(file);
            file = g_steal_pointer(&full);
        }
        g_autoptr(GdkPixbuf) image = export_image(e);
        g_autoptr(GError) error = NULL;
        g_autofree char *buffer = NULL;
        gsize size;
        if (gdk_pixbuf_save_to_buffer(image, &buffer, &size, "png", &error, "compression", "3", NULL) &&
            g_file_set_contents(file, buffer, size, &error)) {
            gtk_label_set_text(GTK_LABEL(e->status), "Снимок сохранён");
            break;
        }
        editor_notice(GTK_WINDOW(dialog), error->message);
    }
    gtk_widget_destroy(dialog);
}

static void select_tool(Editor *e, Icon tool)
{
    for (Icon i = PEN; i <= OCR; ++i) {
        GtkStyleContext *context = gtk_widget_get_style_context(e->buttons[i]);
        if (i == tool) gtk_style_context_add_class(context, "chosen");
        else gtk_style_context_remove_class(context, "chosen");
    }
    if (tool != OCR) {
        e->tool = tool;
        gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(e->color), &e->colors[tool]);
    }
    if (e->reading == (tool == OCR)) return;
    e->reading = tool == OCR;
    gtk_widget_set_sensitive(e->color, !e->reading);
    gtk_widget_set_sensitive(e->buttons[UNDO], !e->reading && e->applied > 0);
    gtk_widget_set_sensitive(e->buttons[REDO], !e->reading && e->applied < e->strokes->len);
    if (e->reading) text_layer_show(e->text, e->image);
    else text_layer_hide(e->text);
    GdkCursor *cursor = e->reading ? gdk_cursor_new_from_name(gdk_display_get_default(), "text") : NULL;
    gdk_window_set_cursor(gtk_widget_get_window(e->canvas), cursor);
    g_clear_object(&cursor);
    gtk_widget_queue_draw(e->canvas);
}

static void color_changed(GtkColorButton *color, Editor *e)
{
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(color), &e->colors[e->tool]);
}

static void action(Editor *e, Icon icon)
{
    if (e->drawing) return;
    if (icon == OCR) select_tool(e, e->reading ? e->tool : OCR);
    else if (icon <= CIRCLE) select_tool(e, icon);
    else if (icon == COPY && e->reading) text_layer_copy(e->text);
    else if (icon == COPY) copy_image(e);
    else if (icon == SAVE) save_image(e);
    else if (icon == NEW) request_capture(LAST_MODE);
    else if (icon == UNDO && !e->reading && e->applied) {
        e->applied--;
        update_history(e);
    } else if (icon == REDO && !e->reading && e->applied < e->strokes->len) {
        e->applied++;
        update_history(e);
    }
}

static gboolean shortcut(GtkWidget *widget, GdkEventKey *event, Editor *e)
{
    if (event->keyval == GDK_KEY_Escape) {
        if (e->reading) action(e, OCR);
        else gtk_widget_destroy(widget);
        return TRUE;
    }
    if (!(event->state & GDK_CONTROL_MASK)) return FALSE;
    switch (gdk_keyval_to_lower(event->keyval)) {
    case GDK_KEY_t: case GDK_KEY_Cyrillic_ie: action(e, OCR); break;
    case GDK_KEY_a: case GDK_KEY_Cyrillic_ef:
        if (!e->reading) return FALSE;
        text_layer_select_all(e->text);
        break;
    case GDK_KEY_c: case GDK_KEY_Cyrillic_es: action(e, COPY); break;
    case GDK_KEY_s: case GDK_KEY_Cyrillic_yeru: action(e, SAVE); break;
    case GDK_KEY_n: case GDK_KEY_Cyrillic_te: action(e, NEW); break;
    case GDK_KEY_z: case GDK_KEY_Cyrillic_ya:
        action(e, event->state & GDK_SHIFT_MASK ? REDO : UNDO); break;
    case GDK_KEY_y: case GDK_KEY_Cyrillic_en: action(e, REDO); break;
    case GDK_KEY_q: case GDK_KEY_Cyrillic_shorti:
        g_application_quit(g_application_get_default()); break;
    default: return FALSE;
    }
    return TRUE;
}
static void clicked(GtkButton *button, Editor *e)
{
    Icon icon = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "icon"));
    action(e, icon);
}

static gboolean symbol(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    GtkStyleContext *style = gtk_widget_get_style_context(widget);
    GdkRGBA color;
    gtk_style_context_get_color(style, gtk_style_context_get_state(style), &color);
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_translate(cr, 0, (gtk_widget_get_allocated_height(widget) - 20) / 2.);
    cairo_scale(cr, 20./24, 20./24);
    draw_icon(cr, GPOINTER_TO_INT(data));
    return TRUE;
}

static void pack(GtkWidget *box, GtkWidget *widget)
{
    gtk_box_pack_start(GTK_BOX(box), widget, FALSE, FALSE, 0);
}

static void button(Editor *e, GtkWidget *bar, Icon icon, const char *name, const char *tip)
{
    GtkWidget *b = e->buttons[icon] = gtk_button_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
    GtkWidget *canvas = gtk_drawing_area_new();
    gtk_widget_set_size_request(canvas, 20, 20);
    g_signal_connect(canvas, "draw", G_CALLBACK(symbol), GINT_TO_POINTER(icon));
    pack(box, canvas);
    if (name) pack(box, gtk_label_new(name));
    gtk_container_add(GTK_CONTAINER(b), box);
    gtk_widget_set_tooltip_text(b, tip);
    atk_object_set_name(gtk_widget_get_accessible(b), tip);
    g_object_set_data(G_OBJECT(b), "icon", GINT_TO_POINTER(icon));
    g_signal_connect(b, "clicked", G_CALLBACK(clicked), e);
    pack(bar, b);
}

static void set_style(void)
{
    static GtkCssProvider *css;
    if (css) return;
    css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "#photo { background: #1b1e28; color: #f0f3ff; }"
        "#photo button { background: transparent; color: #e8edfa; border: 0;"
        " border-radius: 9px; box-shadow: none; text-shadow: none; padding: 8px 10px;"
        " min-width: 20px; min-height: 23px; font-size: 14px; font-weight: 600; }"
        "#photo button:hover { background: #333949; }"
        "#photo button:active { background: #444e63; }"
        "#photo button.chosen { background: #384967; color: #c3dfff; }"
        "#photo button:disabled { color: #6d7281; }"
        "#photo button#save { background: #b2d3ff; color: #10213c; }"
        "#photo button#save:hover { background: #cee3ff; }"
        "#photo button#copy { background: #303645; }"
        "#photo button#copy:hover { background: #41495c; }"
        "#photo #ocr-text, #photo #ocr-text text { background: #232938; color: #eef4ff;"
        " font-size: 15px; caret-color: #b2d3ff; }"
        "#photo #ocr-text text selection { background: #365e98; color: white; }"
        "#photo #footer { color: #bec7dc; font-size: 13px; padding: 2px 8px; }"
        "#photo separator { background: #383d4b; margin: 7px 4px; min-width: 1px; }"
        "#photo colorswatch { min-width: 19px; min-height: 19px; border-radius: 6px; }",
        -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

static void toolbar(Editor *e, GtkWidget *box, gboolean compact)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(bar), 10);
    button(e, bar, NEW, compact ? NULL : "Новый", "Новый снимок (Ctrl+N)");
    pack(bar, gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    button(e, bar, PEN, NULL, "Перо");
    button(e, bar, MARKER, NULL, "Маркер");
    button(e, bar, ARROW, NULL, "Стрелка");
    button(e, bar, CIRCLE, NULL, "Круг · тяните от центра к краю");
    e->color = gtk_color_button_new();
    gtk_widget_set_tooltip_text(e->color, "Цвет инструмента");
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(e->color), FALSE);
    gtk_color_button_set_title(GTK_COLOR_BUTTON(e->color), "Цвет инструмента");
    g_signal_connect(e->color, "color-set", G_CALLBACK(color_changed), e);
    pack(bar, e->color);
    pack(bar, gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    button(e, bar, UNDO, NULL, "Отменить (Ctrl+Z)");
    button(e, bar, REDO, NULL, "Повторить (Ctrl+Y)");
    pack(bar, gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    button(e, bar, OCR, "OCR", "Распознать текст (Ctrl+T)");
    gtk_widget_set_sensitive(e->buttons[UNDO], FALSE);
    gtk_widget_set_sensitive(e->buttons[REDO], FALSE);
    gtk_box_pack_start(GTK_BOX(bar), gtk_label_new(NULL), TRUE, TRUE, 0);
    button(e, bar, COPY, compact ? NULL : "Копировать", "Копировать (Ctrl+C)");
    button(e, bar, SAVE, compact ? NULL : "Сохранить", "Сохранить PNG (Ctrl+S)");
    gtk_widget_set_name(e->buttons[COPY], "copy");
    gtk_widget_set_name(e->buttons[SAVE], "save");
    pack(box, bar);
    gdk_rgba_parse(&e->colors[PEN], "#ff5169");
    gdk_rgba_parse(&e->colors[MARKER], "#ffdf36");
    gdk_rgba_parse(&e->colors[ARROW], "#ff5169");
    gdk_rgba_parse(&e->colors[CIRCLE], "#ff5169");
    select_tool(e, PEN);
}

GtkWidget *editor_create(GdkPixbuf *image)
{
    set_style();
    Editor *e = g_new0(Editor, 1);
    e->image = g_object_ref(image);
    e->width = gdk_pixbuf_get_width(image);
    e->height = gdk_pixbuf_get_height(image);
    e->surface = gdk_cairo_surface_create_from_pixbuf(image, 1, NULL);
    e->strokes = g_ptr_array_new_with_free_func(stroke_free);
    e->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(e->window), "Фотограф");
    g_object_set_data_full(G_OBJECT(e->window), "editor", e, editor_free);
    g_signal_connect(e->window, "key-press-event", G_CALLBACK(shortcut), e);
    GdkDisplay *display = gdk_display_get_default();
    GdkDevice *pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(display));
    int x, y;
    gdk_device_get_position(pointer, NULL, &x, &y);
    GdkRectangle area;
    gdk_monitor_get_workarea(gdk_display_get_monitor_at_point(display, x, y), &area);
    int w = MIN(CLAMP(e->width+48, 934, 1180), area.width-44);
    int h = MIN(CLAMP(e->height+148, 410, 820), area.height-90);
    gtk_window_set_default_size(GTK_WINDOW(e->window), w, h);
    gtk_window_set_position(GTK_WINDOW(e->window), GTK_WIN_POS_CENTER);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_name(box, "photo");
    gtk_container_add(GTK_CONTAINER(e->window), box);
    toolbar(e, box, w < 910);

    e->canvas = gtk_drawing_area_new();
    gtk_widget_set_size_request(e->canvas, 160, 140);
    gtk_widget_add_events(e->canvas, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                          GDK_BUTTON1_MOTION_MASK);
    g_signal_connect(e->canvas, "draw", G_CALLBACK(preview), e);
    g_signal_connect(e->canvas, "button-press-event", G_CALLBACK(begin_stroke), e);
    g_signal_connect(e->canvas, "motion-notify-event", G_CALLBACK(move_stroke), e);
    g_signal_connect(e->canvas, "button-release-event", G_CALLBACK(end_stroke), e);
    gtk_box_pack_start(GTK_BOX(box), e->canvas, TRUE, TRUE, 0);

    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(footer), 9);
    gtk_widget_set_name(footer, "footer");
    g_autofree char *dimensions = g_strdup_printf("%d × %d  ·  PNG", e->width, e->height);
    pack(footer, gtk_label_new(dimensions));
    e->status = gtk_label_new("Скопировано в буфер");
    gtk_label_set_ellipsize(GTK_LABEL(e->status), PANGO_ELLIPSIZE_END);
    e->text = text_layer_new(box, e->canvas, e->status, e->buttons[COPY]);
    gtk_box_pack_end(GTK_BOX(footer), e->status, FALSE, FALSE, 0);
    pack(box, footer);
    return e->window;
}
