#include "photo.h"
#include "shortcuts.h"

typedef struct {
    GtkWidget *dialog, *status, *buttons[SC_COUNT];
    GdkSeat *seat;
    Shortcut recording;
} KeyDialog;

static void status(KeyDialog *ui, const char *text, gboolean warning)
{
    gtk_widget_set_name(ui->status, warning ? "key-warning" : "key-status");
    gtk_label_set_text(GTK_LABEL(ui->status), text);
}

static void refresh(KeyDialog *ui)
{
    gboolean unavailable = FALSE;
    for (Shortcut i = 0; i < SC_COUNT; i++) {
        GtkWidget *button = ui->buttons[i];
        g_autofree char *key = shortcut_label(i);
        gboolean failed = shortcut_unavailable(i);
        unavailable |= failed;
        const char *label = key ? key : "Не назначено";
        gtk_button_set_label(GTK_BUTTON(button), label);
        gtk_widget_set_name(button, failed ? "key-failed" : key ? "key-set" : "key-empty");
        gtk_widget_set_tooltip_text(button, failed ? "Сочетание занято" : key);
        g_autofree char *desc = g_strdup_printf("%s, %s", shortcut_title(i), label);
        atk_object_set_name(gtk_widget_get_accessible(button), desc);
    }
    if (unavailable)
        status(ui, "Не удалось включить отмеченные сочетания.\nВыберите для них другие клавиши.", TRUE);
    else
        status(ui, "Нажмите кнопку справа и введите клавишу или сочетание.\nBackspace — убрать назначение     ·     Esc — отменить ввод", FALSE);
}

static void stop_recording(KeyDialog *ui)
{
    if (ui->recording == SC_COUNT) return;
    ui->recording = SC_COUNT;
    gdk_seat_ungrab(ui->seat);
}

static gboolean focus_out(GtkWidget *widget, GdkEventFocus *event, KeyDialog *ui)
{
    if (ui->recording != SC_COUNT) {
        stop_recording(ui);
        refresh(ui);
    }
    return FALSE;
}

static void record(GtkButton *button, KeyDialog *ui)
{
    Shortcut action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "action"));
    gboolean cancel = ui->recording == action;
    stop_recording(ui);
    refresh(ui);
    if (cancel) return;

    // A keyboard grab lets us record Print Screen and already-bound shortcuts
    // without firing this app's passive grabs or the window manager's actions.
    GdkGrabStatus result = gdk_seat_grab(ui->seat, gtk_widget_get_window(ui->dialog),
        GDK_SEAT_CAPABILITY_KEYBOARD, FALSE, NULL, NULL, NULL, NULL);
    if (result != GDK_GRAB_SUCCESS) {
        status(ui, "Клавиатура занята. Закройте другие меню и повторите.", TRUE);
        return;
    }
    ui->recording = action;
    gtk_widget_set_name(GTK_WIDGET(button), "key-recording");
    gtk_button_set_label(button, "Нажмите клавиши…");
    status(ui, "Можно использовать Ctrl, Alt, Shift и Win.\nBackspace — убрать назначение     ·     Esc — отменить ввод", FALSE);
}

static gboolean pressed(GtkWidget *widget, GdkEventKey *event, KeyDialog *ui)
{
    if (ui->recording == SC_COUNT) return FALSE;
    if (event->is_modifier) return TRUE;
    Shortcut action = ui->recording;
    stop_recording(ui);
    if (event->keyval == GDK_KEY_Escape) {
        refresh(ui);
        return TRUE;
    }
    g_autofree char *error = shortcut_assign(action, event);
    refresh(ui);
    if (error) status(ui, error, TRUE);
    else settings_save();
    return TRUE;
}

static void response(GtkDialog *dialog, gint id, KeyDialog *ui)
{
    stop_recording(ui);
    if (id == GTK_RESPONSE_APPLY) {
        g_autofree char *error = shortcuts_reset();
        refresh(ui);
        if (error) status(ui, error, TRUE);
        else settings_save();
    } else {
        gtk_widget_destroy(GTK_WIDGET(dialog));
    }
}

static void add_section(GtkWidget *list, const char *name)
{
    GtkWidget *header = gtk_label_new(name);
    gtk_widget_set_name(header, "key-section");
    gtk_label_set_xalign(GTK_LABEL(header), 0);
    gtk_box_pack_start(GTK_BOX(list), header, FALSE, FALSE, 0);
}

static void add_row(KeyDialog *ui, GtkWidget *list, Shortcut action)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *title = gtk_label_new(shortcut_title(action));
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_box_pack_start(GTK_BOX(row), title, TRUE, TRUE, 0);
    GtkWidget *button = ui->buttons[action] = gtk_button_new_with_label("");
    GtkWidget *label = gtk_bin_get_child(GTK_BIN(button));
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_size_request(button, 210, -1);
    g_object_set_data(G_OBJECT(button), "action", GINT_TO_POINTER(action));
    g_signal_connect(button, "clicked", G_CALLBACK(record), ui);
    gtk_box_pack_end(GTK_BOX(row), button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(list), row, FALSE, FALSE, 0);
}

void shortcuts_dialog(GtkButton *button, gpointer parent)
{
    KeyDialog *ui = g_new0(KeyDialog, 1);
    ui->recording = SC_COUNT;
    ui->seat = gdk_display_get_default_seat(gdk_display_get_default());
    GtkWidget *dialog = ui->dialog = gtk_dialog_new_with_buttons("Горячие клавиши",
        GTK_WINDOW(parent), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "По умолчанию", GTK_RESPONSE_APPLY, "Готово", GTK_RESPONSE_CLOSE, NULL);
    g_object_set_data_full(G_OBJECT(dialog), "keys-ui", ui, g_free);
    gtk_widget_set_name(dialog, "ph-settings");
    gtk_window_set_default_size(GTK_WINDOW(dialog), 550, 545);
    gtk_window_set_position(GTK_WINDOW(dialog), GTK_WIN_POS_CENTER_ON_PARENT);
    GtkWidget *done = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
    gtk_widget_set_name(done, "done");
    GtkWidget *reset = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), GTK_RESPONSE_APPLY);
    gtk_widget_set_tooltip_text(reset, "Вернуть стандартные назначения всех клавиш");
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_container_set_border_width(GTK_CONTAINER(box), 14);
    ui->status = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(ui->status), TRUE);
    gtk_label_set_xalign(GTK_LABEL(ui->status), 0);
    gtk_widget_set_size_request(ui->status, -1, 46);
    gtk_box_pack_start(GTK_BOX(box), ui->status, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroll), FALSE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(scroll, -1, 150);
    gtk_widget_set_margin_bottom(scroll, 12);
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_widget_set_margin_end(list, 12);
    gtk_container_add(GTK_CONTAINER(scroll), list);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    for (Shortcut i = 0; i < SC_COUNT; i++) {
        if (i == SC_CAPTURE) add_section(list, "Во всей системе");
        if (i == SC_NEW) add_section(list, "В редакторе");
        if (i == SC_PICK_RECT) add_section(list, "На панели захвата");
        add_row(ui, list, i);
    }
    refresh(ui);
    g_signal_connect(dialog, "response", G_CALLBACK(response), ui);
    g_signal_connect(dialog, "key-press-event", G_CALLBACK(pressed), ui);
    g_signal_connect(dialog, "focus-out-event", G_CALLBACK(focus_out), ui);
    g_signal_connect_swapped(dialog, "destroy", G_CALLBACK(stop_recording), ui);
    gtk_widget_show_all(dialog);
    gtk_widget_grab_focus(done);
}
