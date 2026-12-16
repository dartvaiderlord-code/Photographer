#include "photo.h"
#include "shortcuts.h"
#include <gdk/gdkx.h>
#include <math.h>

typedef struct {
    GtkWidget *popup;
    GdkSeat *seat;
    GdkPixbuf *screen;
    cairo_surface_t *background;
    GArray *path, *targets;
    Target *target;
    Point pointer, origin, low, high;
    Mode mode;
    int hover, width, height;
    double scale, bar_x, bar_y;
    gboolean dragging, hidden, grabbed;
} Capture;

static Capture shot;

static const char *mode_keys[] = {"rectangle", "freehand", "window", "fullscreen"};
static Mode saved_mode = LAST_MODE;

static Mode last_mode(void)
{
    if (saved_mode != LAST_MODE) return saved_mode;
    g_autofree char *file = g_build_filename(g_get_user_config_dir(), "photographer", "mode", NULL);
    g_autofree char *value = NULL;
    saved_mode = RECTANGLE;
    if (g_file_get_contents(file, &value, NULL, NULL)) {
        g_strchomp(value);
        for (Mode i = RECTANGLE; i <= FULLSCREEN; ++i)
            if (g_str_equal(value, mode_keys[i])) saved_mode = i;
    }
    return saved_mode;
}

static void remember(Mode mode)
{
    if (mode == last_mode()) return;
    saved_mode = mode;
    g_autofree char *dir = g_build_filename(g_get_user_config_dir(), "photographer", NULL);
    g_autofree char *file = g_build_filename(dir, "mode", NULL);
    if (g_mkdir_with_parents(dir, 0700) || !g_file_set_contents(file, mode_keys[mode], -1, NULL))
        g_printerr("Не удалось сохранить режим снимка в %s\n", file);
}

enum { BAR_WIDTH = 556, BAR_HEIGHT = 54 };
static const int edges[] = {6, 134, 252, 350, 458, 504, 550};
static const char *names[] = {"Область", "Контур", "Окно", "Экран"};
static const char *hints[] = {"Выделите область мышью", "Обведите область мышью",
                              "Нажмите на нужное окно", "Щёлкните или нажмите Enter", "Настройки", "Отмена"};

static void label(cairo_t *cr, const char *text, int x, int y, int size, gboolean bold)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    pango_font_description_set_family(font, "Sans");
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    if (bold) pango_font_description_set_weight(font, PANGO_WEIGHT_SEMIBOLD);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (w > BAR_WIDTH-92) {
        pango_layout_set_width(layout, (BAR_WIDTH-92) * PANGO_SCALE);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_MIDDLE);
        pango_layout_get_pixel_size(layout, &w, &h);
    }
    cairo_move_to(cr, x - w / 2, y - h / 2);
    pango_cairo_show_layout(cr, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}

static void panel(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_set_source_rgba(cr, 0, 0, 0, .23);
    rounded_box(cr, x, y+3, w, h, r);
    cairo_fill(cr);
    rounded_box(cr, x, y, w, h, r);
    theme_source(shot.popup, cr, "ph_surface");
    cairo_fill_preserve(cr);
    theme_source(shot.popup, cr, "ph_border");
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

static void draw_bar(cairo_t *cr)
{
    cairo_save(cr);
    cairo_translate(cr, shot.bar_x, shot.bar_y);
    cairo_scale(cr, shot.scale, shot.scale);
    panel(cr, 0, 0, BAR_WIDTH, BAR_HEIGHT, 15);
    for (int i = 0; i <= CANCEL; ++i) {
        double left = edges[i], width = edges[i+1] - left;
        gboolean active = i == (int)shot.mode;
        if (active || shot.hover == i) {
            rounded_box(cr, left+1, 6, width-2, BAR_HEIGHT-12, 10);
            if (active) theme_source(shot.popup, cr, "ph_action");
            else theme_source(shot.popup, cr, "ph_hover");
            cairo_fill(cr);
        }
        if (active) theme_source(shot.popup, cr, "ph_on_action");
        else theme_source(shot.popup, cr, "ph_text");
        cairo_save(cr);
        cairo_translate(cr, left + 13, 17);
        cairo_scale(cr, 20./24, 20./24);
        draw_mode(cr, i);
        cairo_restore(cr);
        if (i <= FULLSCREEN)
            label(cr, names[i], (int)(left + width/2 + 13), BAR_HEIGHT/2, 14, TRUE);
    }
    int hint = shot.hover >= 0 ? shot.hover : (int)shot.mode;
    g_autofree char *hide = shortcut_label(SC_HIDE);
    g_autofree char *message = hide
        ? g_strdup_printf("%s    ·    %s — скрыть панель    ·    Esc", hints[hint], hide)
        : g_strdup_printf("%s    ·    Esc", hints[hint]);
    panel(cr, 38, 63, BAR_WIDTH-76, 30, 11);
    theme_source(shot.popup, cr, "ph_subtle");
    label(cr, message, BAR_WIDTH/2, 78, 12, FALSE);
    cairo_restore(cr);
}

static GdkRectangle bounds(void)
{
    if (shot.mode == WINDOW && shot.target) return shot.target->bounds;
    if (shot.mode == FREEHAND) return selection_bounds(shot.low, shot.high, shot.width, shot.height);
    return selection_bounds(shot.origin, shot.pointer, shot.width, shot.height);
}

static void draw_size(cairo_t *cr, GdkRectangle area)
{
    char text[64];
    g_snprintf(text, sizeof text, "%d × %d", area.width, area.height);
    double s = shot.scale;
    double x = CLAMP(area.x + area.width/2.0 - 65*s, 4, shot.width - 130*s - 4);
    double y = area.y - 41*s;
    if (y < 3 || (!shot.dragging && !shot.hidden && y < shot.bar_y + 110*s))
        y = MIN(area.y + area.height + 9*s, shot.height - 36*s);
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, s, s);
    panel(cr, 0, 0, 130, 32, 10);
    theme_source(shot.popup, cr, "ph_text");
    label(cr, text, 65, 16, 14, TRUE);
    cairo_restore(cr);
}

static gboolean draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    cairo_set_source_surface(cr, shot.background, 0, 0);
    cairo_paint(cr);
    gboolean selected = shot.dragging || (shot.mode == WINDOW && shot.target);
    GdkRectangle area = bounds();
    if (selected) {
        if (shot.mode == FREEHAND) {
            path_trace(cr, shot.path);
            cairo_close_path(cr);
        } else {
            gdk_cairo_rectangle(cr, &area);
        }
    }
    cairo_path_t *outline = cairo_copy_path(cr);
    cairo_rectangle(cr, 0, 0, shot.width, shot.height);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_set_source_rgba(cr, .025, .04, .08, .48);
    cairo_fill(cr);
    if (selected) {
        cairo_append_path(cr, outline);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_set_line_width(cr, 3 * shot.scale);
        cairo_set_source_rgba(cr, 0, .12, .26, .8);
        cairo_stroke_preserve(cr);
        cairo_set_line_width(cr, 1.7 * shot.scale);
        cairo_set_source_rgb(cr, .46, .78, 1);
        cairo_stroke(cr);
        draw_size(cr, area);
    }
    cairo_path_destroy(outline);
    if (!shot.dragging && !shot.hidden) draw_bar(cr);
    return TRUE;
}

static int bar_hit(Point p)
{
    if (shot.hidden || shot.dragging) return -1;
    double x = (p.x - shot.bar_x) / shot.scale;
    double y = (p.y - shot.bar_y) / shot.scale;
    if (x < 0 || x >= BAR_WIDTH || y < 0 || y > BAR_HEIGHT) return -1;
    for (int i = 0; i <= CANCEL; ++i)
        if (x < edges[i+1]) return i;
    return CANCEL;
}

static Target *target_at(Point p)
{
    if (shot.mode != WINDOW) return NULL;
    if (!shot.targets) shot.targets = window_targets();
    for (guint i = shot.targets->len; i > 0; i--) {
        Target *target = &g_array_index(shot.targets, Target, i-1);
        GdkRectangle b = target->bounds;
        if (p.x >= b.x && p.x < b.x+b.width && p.y >= b.y && p.y < b.y+b.height)
            return target;
    }
    return NULL;
}

static void update_pointer(double x, double y, gboolean force)
{
    GdkRectangle previous = bounds();
    // The last physical pixel is also the only way to reach the outer edge.
    if (shot.dragging) {
        if (x == shot.width - 1) x = shot.width;
        if (y == shot.height - 1) y = shot.height;
    }
    shot.pointer = (Point){x, y};
    int hover = bar_hit(shot.pointer);
    Target *target = hover < 0 ? target_at(shot.pointer) : NULL;
    if (!force && !shot.dragging && hover == shot.hover && target == shot.target) return;
    if (shot.dragging && shot.mode == FREEHAND) {
        g_array_append_val(shot.path, shot.pointer);
        shot.low.x = MIN(shot.low.x, x);
        shot.low.y = MIN(shot.low.y, y);
        shot.high.x = MAX(shot.high.x, x);
        shot.high.y = MAX(shot.high.y, y);
    }
    shot.hover = hover;
    shot.target = target;
    if (!force && shot.dragging) {
        // Limit repaints to the moving outline and the dimensions badge.
        GdkRectangle dirty, current = bounds();
        gdk_rectangle_union(&previous, &current, &dirty);
        int dx = ceil(74*shot.scale), dy = ceil(48*shot.scale);
        gtk_widget_queue_draw_area(shot.popup, dirty.x-dx, dirty.y-dy,
                                   dirty.width + 2*dx, dirty.height + 2*dy);
    } else {
        gtk_widget_queue_draw(shot.popup);
    }
}

gboolean capture_active(void)
{
    return shot.popup != NULL;
}

static void close_overlay(void)
{
    if (shot.grabbed) gdk_seat_ungrab(shot.seat);
    gtk_widget_destroy(shot.popup);
    g_clear_object(&shot.screen);
    cairo_surface_destroy(shot.background);
    g_clear_pointer(&shot.path, g_array_unref);
    g_clear_pointer(&shot.targets, g_array_unref);
    shot = (Capture){0};
}

void capture_cancel(void)
{
    close_overlay();
    capture_finish(NULL);
}

static gboolean capture_raised(gpointer data)
{
    Target *target = data;
    GdkDisplay *display = gdk_display_get_default();
    gdk_x11_display_error_trap_push(display);
    GdkWindow *frame = gdk_x11_window_foreign_new_for_display(display, target->frame);
    GdkPixbuf *result = NULL;
    if (frame && gdk_window_is_viewable(frame))
        result = gdk_pixbuf_get_from_window(frame, target->inset_x, target->inset_y,
                                             target->bounds.width, target->bounds.height);
    g_clear_object(&frame);
    if (gdk_x11_display_error_trap_pop(display)) g_clear_object(&result);
    if (!result) editor_notice(NULL, "Окно недоступно. Повторите снимок.");
    capture_finish(result);
    return G_SOURCE_REMOVE;
}

static void select_window(void)
{
    if (!shot.target) return;
    Target target = *shot.target;
    GdkPixbuf *result = window_snapshot(&target);
    close_overlay();
    if (result) {
        capture_finish(result);
    } else {
        // With compositing disabled, reveal obscured pixels before reading the frame.
        window_activate(&target);
        g_timeout_add_full(G_PRIORITY_DEFAULT, 120, capture_raised,
                           g_memdup2(&target, sizeof target), g_free);
    }
}

static void choose_mode(Mode mode)
{
    if (mode == OPTIONS) {
        show_settings();
        return;
    }
    if (mode == CANCEL) {
        capture_cancel();
        return;
    }
    remember(mode);
    if (mode == FULLSCREEN) {
        GdkPixbuf *result = g_object_ref(shot.screen);
        close_overlay();
        capture_finish(result);
    } else {
        shot.mode = mode;
        update_pointer(shot.pointer.x, shot.pointer.y, TRUE);
    }
}

static gboolean pressed(GtkWidget *widget, GdkEventButton *event, gpointer data)
{
    if (event->button == 3) {
        capture_cancel();
    } else if (event->button == 1 && !shot.dragging) {
        update_pointer(event->x, event->y, TRUE);
        if (shot.hover >= 0) choose_mode(shot.hover);
        else if (shot.mode == WINDOW) select_window();
        else if (shot.mode == FULLSCREEN) choose_mode(FULLSCREEN);
        else {
            shot.dragging = TRUE;
            shot.origin = shot.pointer;
            if (shot.origin.x == shot.width-1) shot.origin.x = shot.width;
            if (shot.origin.y == shot.height-1) shot.origin.y = shot.height;
            shot.low = shot.high = shot.origin;
            g_array_set_size(shot.path, 0);
            g_array_append_val(shot.path, shot.origin);
        }
    }
    return TRUE;
}

static gboolean moved(GtkWidget *widget, GdkEventMotion *event, gpointer data)
{
    update_pointer(event->x, event->y, FALSE);
    return TRUE;
}

static gboolean released(GtkWidget *widget, GdkEventButton *event, gpointer data)
{
    if (!shot.dragging || event->button != 1) return TRUE;
    update_pointer(event->x, event->y, TRUE);
    GdkRectangle area = bounds();
    shot.dragging = FALSE;
    if (area.width < 2 || area.height < 2) return TRUE;
    GdkPixbuf *result = selection_crop(shot.screen, area, shot.mode == FREEHAND ? shot.path : NULL);
    if (result) {
        close_overlay();
        capture_finish(result);
    }
    return TRUE;
}

static gboolean key(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    guint k = event->keyval;
    if (k == GDK_KEY_Escape) capture_cancel();
    else if (!shot.dragging) {
        Shortcut action = shortcut_match(event, TRUE);
        if (action == SC_SETTINGS) show_settings();
        else if (action >= SC_PICK_RECT && action <= SC_PICK_SCREEN) choose_mode(action - SC_PICK_RECT);
        else if (action == SC_NEXT) choose_mode(shot.mode >= WINDOW ? RECTANGLE : shot.mode+1);
        else if (action == SC_HIDE) {
            shot.hidden = !shot.hidden;
            update_pointer(shot.pointer.x, shot.pointer.y, TRUE);
        } else if (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter) {
            if (shot.mode == WINDOW) select_window();
            if (shot.mode == FULLSCREEN) choose_mode(FULLSCREEN);
        }
    }
    return TRUE;
}

static gboolean grab_lost(GtkWidget *widget, GdkEventGrabBroken *event, gpointer data)
{
    if (shot.popup == widget && !event->implicit && !event->grab_window) capture_cancel();
    return FALSE;
}

void capture_start(Mode mode)
{
    GdkWindow *root = gdk_get_default_root_window();
    GdkDisplay *display = gdk_display_get_default();
    shot.width = gdk_window_get_width(root);
    shot.height = gdk_window_get_height(root);
    shot.screen = gdk_pixbuf_get_from_window(root, 0, 0, shot.width, shot.height);
    if (!shot.screen) {
        editor_notice(NULL, "Не удалось прочитать экран X11.");
        capture_finish(NULL);
        return;
    }
    // Only the explicit --fullscreen command bypasses the mode picker.
    if (mode != LAST_MODE) remember(mode);
    if (mode == FULLSCREEN) {
        capture_finish(g_steal_pointer(&shot.screen));
        return;
    }

    shot.mode = mode == LAST_MODE ? last_mode() : mode;
    shot.path = g_array_new(FALSE, FALSE, sizeof(Point));
    shot.background = gdk_cairo_surface_create_from_pixbuf(shot.screen, 1, NULL);
    shot.seat = gdk_display_get_default_seat(display);
    int x, y;
    gdk_device_get_position(gdk_seat_get_pointer(shot.seat), NULL, &x, &y);
    GdkRectangle monitor;
    gdk_monitor_get_geometry(gdk_display_get_monitor_at_point(display, x, y), &monitor);
    double dpi = gdk_screen_get_resolution(gdk_screen_get_default());
    shot.scale = MIN(CLAMP(dpi/96., 1., 2.), (monitor.width-16.) / BAR_WIDTH);
    shot.bar_x = round(monitor.x + (monitor.width-BAR_WIDTH*shot.scale)/2);
    shot.bar_y = monitor.y + round(20*shot.scale);

    shot.popup = gtk_window_new(GTK_WINDOW_POPUP);
    GtkWindow *window = GTK_WINDOW(shot.popup);
    gtk_window_set_title(window, "Photographer Capture");
    gtk_window_move(window, 0, 0);
    gtk_window_resize(window, shot.width, shot.height);
    gtk_widget_set_app_paintable(shot.popup, TRUE);
    gtk_widget_add_events(shot.popup, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK |
                          GDK_BUTTON_RELEASE_MASK | GDK_KEY_PRESS_MASK);
    g_signal_connect(shot.popup, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(shot.popup, "motion-notify-event", G_CALLBACK(moved), NULL);
    g_signal_connect(shot.popup, "button-press-event", G_CALLBACK(pressed), NULL);
    g_signal_connect(shot.popup, "button-release-event", G_CALLBACK(released), NULL);
    g_signal_connect(shot.popup, "key-press-event", G_CALLBACK(key), NULL);
    g_signal_connect(shot.popup, "grab-broken-event", G_CALLBACK(grab_lost), NULL);
    update_pointer(x, y, TRUE);
    gtk_widget_show(shot.popup);
    GdkCursor *cursor = gdk_cursor_new_from_name(display, "crosshair");
    GdkGrabStatus status = gdk_seat_grab(shot.seat, gtk_widget_get_window(shot.popup),
        GDK_SEAT_CAPABILITY_POINTER | GDK_SEAT_CAPABILITY_KEYBOARD, FALSE, cursor, NULL, NULL, NULL);
    g_clear_object(&cursor);
    shot.grabbed = status == GDK_GRAB_SUCCESS;
    if (!shot.grabbed) {
        capture_cancel();
        editor_notice(NULL, "Не удалось получить управление мышью и клавиатурой. Закройте меню и повторите снимок.");
    }
}
