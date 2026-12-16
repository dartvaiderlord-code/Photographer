#include "text-layer.h"
#include "ocr.h"

struct TextLayer {
    GtkWidget *canvas, *status, *copy;
    gboolean active;
    GtkTextBuffer *buffer;
    GCancellable *pending;
    OcrResult *result;
    int anchor;
};

static void cancel_pending(TextLayer *layer)
{
    if (layer->pending) g_cancellable_cancel(layer->pending);
    g_clear_object(&layer->pending);
}

TextLayer *text_layer_new(GtkWidget *canvas, GtkWidget *status, GtkWidget *copy)
{
    TextLayer *layer = g_new0(TextLayer, 1);
    layer->anchor = -1;
    layer->canvas = canvas;
    layer->status = status;
    layer->copy = copy;
    // A non-visual buffer keeps Unicode selection offsets without resizing the canvas.
    layer->buffer = gtk_text_buffer_new(NULL);
    g_signal_connect_object(layer->buffer, "mark-set", G_CALLBACK(gtk_widget_queue_draw),
                            canvas, G_CONNECT_SWAPPED);
    g_signal_connect_swapped(canvas, "destroy", G_CALLBACK(cancel_pending), layer);
    return layer;
}

void text_layer_free(TextLayer *layer)
{
    cancel_pending(layer);
    preview_text_close();
    g_object_unref(layer->buffer);
    g_clear_pointer(&layer->result, ocr_result_free);
    g_free(layer);
}

static gboolean has_text(TextLayer *layer)
{
    return layer->result && layer->result->words->len;
}

static void show_result(TextLayer *layer)
{
    gtk_widget_set_sensitive(layer->copy, has_text(layer));
    gtk_label_set_text(GTK_LABEL(layer->status), has_text(layer)
        ? "Выделите текст на снимке · Ctrl+C"
        : "Текст не найден");
    gtk_widget_queue_draw(layer->canvas);
}

static void recognized(GObject *source, GAsyncResult *result, gpointer data)
{
    // A closed editor or a subsequent request has already cancelled this job.
    if (g_cancellable_is_cancelled(g_task_get_cancellable(G_TASK(result)))) return;
    TextLayer *layer = data;
    g_clear_object(&layer->pending);
    g_autoptr(GError) error = NULL;
    layer->result = ocr_finish(result, &error);
    if (!layer->result) {
        gtk_label_set_text(GTK_LABEL(layer->status), error->message);
        gtk_widget_set_tooltip_text(layer->status, error->message);
        return;
    }
    gtk_text_buffer_set_text(layer->buffer, layer->result->text, -1);
    show_result(layer);
}

void text_layer_show(TextLayer *layer, GdkPixbuf *source)
{
    layer->active = TRUE;
    gtk_widget_set_tooltip_text(layer->copy, "Скопировать выделенный текст или весь текст (Ctrl+C)");
    if (layer->result) {
        show_result(layer);
        return;
    }
    gtk_widget_set_sensitive(layer->copy, FALSE);
    gtk_text_buffer_set_text(layer->buffer, "", 0);
    gtk_label_set_text(GTK_LABEL(layer->status), "Распознаю текст…");
    layer->pending = g_cancellable_new();
    ocr_start(source, layer->pending, recognized, layer);
}

void text_layer_hide(TextLayer *layer)
{
    cancel_pending(layer);
    layer->anchor = -1;
    layer->active = FALSE;
    preview_text_close();
    gtk_widget_set_tooltip_text(layer->status, NULL);
    gtk_widget_set_sensitive(layer->copy, TRUE);
    gtk_widget_set_tooltip_text(layer->copy, "Копировать снимок (Ctrl+C)");
    gtk_label_set_text(GTK_LABEL(layer->status), "Режим рисования");
}

static OcrWord word_at(TextLayer *layer, int index)
{
    return g_array_index(layer->result->words, OcrWord, index);
}

void text_layer_draw(TextLayer *layer, cairo_t *cr, double zoom)
{
    if (!has_text(layer)) return;
    GtkTextIter a, b;
    gboolean selection = gtk_text_buffer_get_selection_bounds(layer->buffer, &a, &b);
    int start = gtk_text_iter_get_offset(&a), end = gtk_text_iter_get_offset(&b);
    for (guint i = 0; i < layer->result->words->len; i++) {
        OcrWord word = word_at(layer, i);
        GdkRectangle r = word.bounds;
        gboolean active = selection && start < word.end && end > word.start;
        if (active) {
            cairo_set_source_rgba(cr, .12, .51, 1, .40);
            double advance = (double)r.width / (word.end-word.start);
            double x = r.x + MAX(0, start-word.start) * advance;
            double width = (MIN(end, word.end) - MAX(start, word.start)) * advance;
            cairo_rectangle(cr, x-2, r.y-2, width+4, r.height+4);
            cairo_fill(cr);
        }
        cairo_set_source_rgba(cr, .10, .54, 1, active ? 1 : .65);
        cairo_rectangle(cr, r.x, r.y+r.height+1, r.width, (active ? 2 : 1)/zoom);
        cairo_fill(cr);
    }
}

static int nearest(TextLayer *layer, Point p, gboolean dragging)
{
    if (!has_text(layer)) return -1;
    int index = -1;
    double best = dragging ? G_MAXDOUBLE : 144.;
    for (guint i = 0; i < layer->result->words->len; i++) {
        GdkRectangle r = word_at(layer, i).bounds;
        double dx = p.x - CLAMP(p.x, r.x, r.x+r.width);
        double dy = p.y - CLAMP(p.y, r.y, r.y+r.height);
        double distance = dx*dx + 4*dy*dy;
        if (distance < best) {
            index = i;
            best = distance;
        }
    }
    return index;
}

static void select_words(TextLayer *layer, int anchor, int current)
{
    GtkTextIter start, end;
    int first = word_at(layer, MIN(anchor, current)).start;
    int last = word_at(layer, MAX(anchor, current)).end;
    gtk_text_buffer_get_iter_at_offset(layer->buffer, &start, first);
    gtk_text_buffer_get_iter_at_offset(layer->buffer, &end, last);
    if (current < anchor) gtk_text_buffer_select_range(layer->buffer, &start, &end);
    else gtk_text_buffer_select_range(layer->buffer, &end, &start);
}

void text_layer_press(TextLayer *layer, Point p)
{
    preview_text_close();
    layer->anchor = nearest(layer, p, FALSE);
    if (has_text(layer)) show_result(layer);
    if (layer->anchor >= 0) select_words(layer, layer->anchor, layer->anchor);
    else {
        GtkTextIter start;
        gtk_text_buffer_get_start_iter(layer->buffer, &start);
        gtk_text_buffer_place_cursor(layer->buffer, &start);
    }
}

void text_layer_drag(TextLayer *layer, Point p)
{
    if (layer->anchor >= 0) select_words(layer, layer->anchor, nearest(layer, p, TRUE));
}

void text_layer_release(TextLayer *layer)
{
    layer->anchor = -1;
}

void text_layer_select_all(TextLayer *layer)
{
    if (!has_text(layer)) return;
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(layer->buffer, &start, &end);
    gtk_text_buffer_select_range(layer->buffer, &start, &end);
}

gboolean text_layer_key(TextLayer *layer, const GdkEventKey *event)
{
    if (!has_text(layer)) return FALSE;
    GtkTextIter cursor;
    GtkTextBuffer *buffer = layer->buffer;
    gtk_text_buffer_get_iter_at_mark(buffer, &cursor, gtk_text_buffer_get_insert(buffer));
    switch (event->keyval) {
    case GDK_KEY_Home: gtk_text_buffer_get_start_iter(buffer, &cursor); break;
    case GDK_KEY_End: gtk_text_buffer_get_end_iter(buffer, &cursor); break;
    case GDK_KEY_Right: gtk_text_iter_forward_cursor_position(&cursor); break;
    case GDK_KEY_Left: gtk_text_iter_backward_cursor_position(&cursor); break;
    default: return FALSE;
    }
    if (event->state & GDK_SHIFT_MASK)
        gtk_text_buffer_move_mark(buffer, gtk_text_buffer_get_insert(buffer), &cursor);
    else gtk_text_buffer_place_cursor(buffer, &cursor);
    return TRUE;
}

void text_layer_copy(TextLayer *layer)
{
    if (!has_text(layer)) return;
    GtkTextIter a, b;
    if (!gtk_text_buffer_get_selection_bounds(layer->buffer, &a, &b))
        gtk_text_buffer_get_bounds(layer->buffer, &a, &b);
    g_autofree char *text = gtk_text_buffer_get_text(layer->buffer, &a, &b, FALSE);
    gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), text, -1);
    gtk_label_set_text(GTK_LABEL(layer->status), "Текст скопирован");
    preview_text(text);
}

static void copy_all(TextLayer *layer)
{
    text_layer_select_all(layer);
    text_layer_copy(layer);
}

static void menu_item(GtkWidget *menu, const char *title, GCallback callback, gpointer data)
{
    GtkWidget *item = gtk_menu_item_new_with_label(title);
    g_signal_connect_swapped(item, "activate", callback, data);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
}

void text_layer_menu(TextLayer *layer, Point p, GdkEventButton *event, GtkWidget *toggle)
{
    GtkWidget *menu = gtk_menu_new();
    gtk_menu_set_reserve_toggle_size(GTK_MENU(menu), FALSE);
    gtk_menu_attach_to_widget(GTK_MENU(menu), layer->canvas, NULL);
    g_signal_connect(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), NULL);
    if (layer->active) {
        if (has_text(layer)) {
            int index = nearest(layer, p, FALSE);
            if (index >= 0) {
                OcrWord word = word_at(layer, index);
                GtkTextIter start, end;
                if (!gtk_text_buffer_get_selection_bounds(layer->buffer, &start, &end) ||
                    gtk_text_iter_get_offset(&start) >= word.end ||
                    gtk_text_iter_get_offset(&end) <= word.start)
                    select_words(layer, index, index);
            }
            if (gtk_text_buffer_get_has_selection(layer->buffer))
                menu_item(menu, "Копировать текст", G_CALLBACK(text_layer_copy), layer);
            menu_item(menu, "Копировать весь текст", G_CALLBACK(copy_all), layer);
            menu_item(menu, "Выделить всё", G_CALLBACK(text_layer_select_all), layer);
        }
        menu_item(menu, "Закрыть OCR", G_CALLBACK(gtk_button_clicked), toggle);
    } else {
        menu_item(menu, "Распознать текст (OCR)", G_CALLBACK(gtk_button_clicked), toggle);
        menu_item(menu, "Копировать снимок", G_CALLBACK(gtk_button_clicked), layer->copy);
    }
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent *)event);
}
