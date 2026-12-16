#include "photo.h"
#include "shortcuts.h"
#include <errno.h>

typedef enum { SYSTEM, LIGHT, DARK } Theme;

static const char *theme_keys[] = {"system", "light", "dark"};
static Theme theme = SYSTEM;
static gboolean show_popup = TRUE;
static GtkWidget *dialog;
static GtkCssProvider *provider;

// GTK resolves the symbolic names again when the desktop changes themes.
// The Cairo controls look up these same colours from their widget's context.
static const char *palettes[] = {
    [SYSTEM] =
        "@define-color ph_surface @theme_bg_color;"
        "@define-color ph_text @theme_fg_color;"
        "@define-color ph_action @theme_selected_bg_color;"
        "@define-color ph_on_action @theme_selected_fg_color;"
        "@define-color ph_canvas mix(@ph_surface, @ph_text, 0.07);",
    [LIGHT] =
        "@define-color ph_surface #ffffff;"
        "@define-color ph_text #202b40;"
        "@define-color ph_action #225eb5;"
        "@define-color ph_on_action #ffffff;"
        "@define-color ph_canvas #e9edf4;",
    [DARK] =
        "@define-color ph_surface #1b1e28;"
        "@define-color ph_text #eef3ff;"
        "@define-color ph_action #b2d3ff;"
        "@define-color ph_on_action #10213c;"
        "@define-color ph_canvas #11131a;"
};

static const char css[] =
    "@define-color ph_subtle mix(@ph_surface, @ph_text, 0.76);"
    "@define-color ph_border mix(@ph_surface, @ph_text, 0.24);"
    "@define-color ph_soft mix(@ph_surface, @ph_text, 0.09);"
    "@define-color ph_hover mix(@ph_surface, @ph_text, 0.15);"
    "@define-color ph_tile mix(@ph_canvas, @ph_text, 0.13);"
    "@define-color ph_tile_alt mix(@ph_canvas, @ph_text, 0.20);"
    "#photo, #ph-settings, #snapshot, #ph-ocr-popup { background: @ph_surface; color: @ph_text; }"
    "#photo button, #ph-settings button, #snapshot button, #ph-ocr-popup button {"
    " background: transparent; color: @ph_text; border: 0; border-radius: 9px;"
    " box-shadow: none; text-shadow: none; padding: 8px 10px; min-width: 20px; min-height: 23px;"
    " font-size: 14px; font-weight: 600; }"
    "#photo button:hover, #ph-settings button:hover, #snapshot button:hover,"
    "#ph-ocr-popup button:hover { background: @ph_hover; }"
    "#photo button:active { background: @ph_border; }"
    "#photo button.chosen { background: mix(@ph_surface, @ph_action, 0.24); color: @ph_text; }"
    "#photo button:disabled { color: mix(@ph_surface, @ph_text, 0.42); }"
    "#photo button#save, #ph-settings button#done, #ph-settings button:checked {"
    " background: @ph_action; color: @ph_on_action; }"
    "#photo button#save:hover, #ph-settings button#done:hover {"
    " background: mix(@ph_action, @ph_text, 0.12); }"
    "#photo button#copy, #ph-settings button { background: @ph_soft; }"
    "#photo button#copy:hover { background: @ph_hover; }"
    "#photo #footer { color: @ph_subtle; font-size: 13px; padding: 2px 8px; }"
    "#photo separator { background: @ph_border; margin: 7px 4px; min-width: 1px; }"
    "#photo colorswatch { min-width: 19px; min-height: 19px; border-radius: 6px; }"
    "#snapshot, #ph-ocr-popup { border: 1px solid @ph_border; }"
    "#snapshot button { font-size: 14px; font-weight: normal; padding: 9px; }"
    "#snapshot #edit-link { font-size: 13px; color: @ph_subtle; }"
    "#snapshot #dismiss, #ph-ocr-popup #dismiss { color: @ph_subtle; font-size: 21px; }"
    "#ph-ocr-popup label { font-size: 15px; }"
    "#ph-ocr-popup button { padding: 4px 6px; }"
    "#ph-settings #section { font-size: 16px; font-weight: 600; }"
    "#ph-settings #explanation { color: @ph_subtle; font-size: 13px; }"
    "#ph-settings button#done { padding: 6px 22px; }"
    "#ph-settings #key-section { font-size: 15px; font-weight: bold; padding: 12px 0 4px; }"
    "#ph-settings #key-status { color: @ph_subtle; font-size: 14px; }"
    "#ph-settings #key-warning, #ph-settings button#key-failed {"
    " background: mix(@ph_surface, #f34540, 0.18); color: @ph_text; border-radius: 6px; padding: 3px 8px; }"
    "#ph-settings button#key-set, #ph-settings button#key-empty { padding: 5px 8px; }"
    "#ph-settings button#key-empty { color: @ph_subtle; font-weight: normal; }"
    "#ph-settings button#key-recording { background: @ph_action; color: @ph_on_action; padding: 5px 8px; }";

void theme_source(GtkWidget *widget, cairo_t *cr, const char *name)
{
    GtkStyleContext *context = gtk_widget_get_style_context(widget);
    GdkRGBA color;
    if (!gtk_style_context_lookup_color(context, name, &color))
        gtk_style_context_get_color(context, gtk_style_context_get_state(context), &color);
    gdk_cairo_set_source_rgba(cr, &color);
}

static void apply_theme(void)
{
    GtkSettings *gtk = gtk_settings_get_default();
    if (theme == SYSTEM) {
        gtk_settings_reset_property(gtk, "gtk-theme-name");
        gtk_settings_reset_property(gtk, "gtk-application-prefer-dark-theme");
    } else {
        // This only affects this process, including its stock GTK menus and dialogs.
        g_object_set(gtk, "gtk-theme-name", "Adwaita",
                     "gtk-application-prefer-dark-theme", theme == DARK, NULL);
    }
    g_autofree char *style = g_strconcat(palettes[theme], css, NULL);
    gtk_css_provider_load_from_data(provider, style, -1, NULL);
}

static char *settings_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "photographer", "settings.ini", NULL);
}

void settings_init(void)
{
    g_autofree char *path = settings_path();
    g_autoptr(GKeyFile) file = g_key_file_new();
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL)) {
        g_autofree char *name = g_key_file_get_string(file, "Appearance", "theme", NULL);
        for (guint i = 0; i < G_N_ELEMENTS(theme_keys); ++i)
            if (g_strcmp0(name, theme_keys[i]) == 0) theme = i;
        g_autoptr(GError) error = NULL;
        gboolean value = g_key_file_get_boolean(file, "OCR", "show-popup", &error);
        if (!error) show_popup = value;
    }
    shortcuts_init(file);
    provider = gtk_css_provider_new();
    apply_theme();
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

gboolean settings_show_ocr_popup(void)
{
    return show_popup;
}

void settings_save(void)
{
    g_autoptr(GKeyFile) file = g_key_file_new();
    shortcuts_save(file);
    g_key_file_set_string(file, "Appearance", "theme", theme_keys[theme]);
    g_key_file_set_boolean(file, "OCR", "show-popup", show_popup);
    g_autofree char *path = settings_path();
    g_autofree char *dir = g_path_get_dirname(path);
    g_autoptr(GError) error = NULL;
    if (g_mkdir_with_parents(dir, 0700) || !g_key_file_save_to_file(file, path, &error)) {
        g_autofree char *message = g_strdup_printf("Не удалось сохранить настройки.\n%s",
                                                  error ? error->message : g_strerror(errno));
        editor_notice(GTK_WINDOW(dialog), message);
    }
}

static void theme_changed(GtkToggleButton *button, gpointer data)
{
    if (!gtk_toggle_button_get_active(button)) return;
    theme = GPOINTER_TO_INT(data);
    apply_theme();
    settings_save();
}

static void popup_changed(GtkSwitch *toggle, GParamSpec *spec, gpointer data)
{
    show_popup = gtk_switch_get_active(toggle);
    if (!show_popup) preview_text_close();
    settings_save();
}

static GtkWidget *caption(const char *text, const char *name)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_widget_set_name(label, name);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    return label;
}

GtkWidget *settings_open(GtkWindow *parent)
{
    if (dialog) {
        gtk_window_present(GTK_WINDOW(dialog));
        return dialog;
    }
    dialog = gtk_dialog_new_with_buttons("Настройки Фотографа", parent,
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, "Готово", GTK_RESPONSE_CLOSE, NULL);
    gtk_widget_set_name(dialog, "ph-settings");
    gtk_window_set_application(GTK_WINDOW(dialog), GTK_APPLICATION(g_application_get_default()));
    gtk_window_set_position(GTK_WINDOW(dialog), parent ? GTK_WIN_POS_CENTER_ON_PARENT : GTK_WIN_POS_CENTER);
    gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
    GtkWidget *done = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);
    gtk_widget_set_name(done, "done");
    gtk_widget_set_margin_end(done, 14);
    gtk_widget_set_margin_bottom(done, 12);
    g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    g_signal_connect(dialog, "destroy", G_CALLBACK(gtk_widget_destroyed), &dialog);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), box);
    gtk_container_add(GTK_CONTAINER(box), caption("Тема оформления", "section"));

    GtkWidget *choices = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(choices), TRUE);
    gtk_container_add(GTK_CONTAINER(box), choices);
    const char *labels[] = {"Системная", "Светлая", "Тёмная"};
    GtkRadioButton *group = NULL;
    for (guint i = 0; i < G_N_ELEMENTS(labels); i++) {
        GtkWidget *button = gtk_radio_button_new_with_label_from_widget(group, labels[i]);
        group = GTK_RADIO_BUTTON(button);
        gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(button), FALSE);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), i == theme);
        g_signal_connect(button, "toggled", G_CALLBACK(theme_changed), GUINT_TO_POINTER(i));
        gtk_container_add(GTK_CONTAINER(choices), button);
    }
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 28);
    gtk_widget_set_margin_top(row, 10);
    gtk_container_add(GTK_CONTAINER(box), row);
    GtkWidget *description = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_container_add(GTK_CONTAINER(row), description);
    GtkWidget *name = caption("Показывать скопированный текст", "section");
    gtk_container_add(GTK_CONTAINER(description), name);
    gtk_container_add(GTK_CONTAINER(description), caption("Всплывающее окно OCR на 5 секунд", "explanation"));
    GtkWidget *toggle = gtk_switch_new();
    gtk_widget_set_valign(toggle, GTK_ALIGN_CENTER);
    gtk_label_set_mnemonic_widget(GTK_LABEL(name), toggle);
    atk_object_set_name(gtk_widget_get_accessible(toggle), "Показывать скопированный текст OCR");
    gtk_switch_set_active(GTK_SWITCH(toggle), show_popup);
    g_signal_connect(toggle, "notify::active", G_CALLBACK(popup_changed), NULL);
    gtk_box_pack_end(GTK_BOX(row), toggle, FALSE, FALSE, 0);
    GtkWidget *keys = gtk_button_new_with_label("Горячие клавиши  →");
    gtk_widget_set_margin_top(keys, 6);
    g_signal_connect(keys, "clicked", G_CALLBACK(shortcuts_dialog), dialog);
    gtk_container_add(GTK_CONTAINER(box), keys);
    gtk_widget_show_all(dialog);
    gtk_window_present(GTK_WINDOW(dialog));
    return dialog;
}
