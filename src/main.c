#include "photo.h"
#include <gdk/gdkx.h>
#include <string.h>
#include <locale.h>

static GtkApplication *app;
static GtkWidget *editor;
static gboolean pending, shortcut_ok, quick;
static guint capture_timer;

static const char help[] =
    "Фотограф " VERSION " — снимки экрана в X11\n"
    "photographer [параметр]\n"
    "  Без параметров откроется последний выбранный режим.\n"
    "  --rectangle    Выделить прямоугольник\n"
    "  --freehand     Обвести произвольную область\n"
    "  --window       Выбрать окно\n"
    "  --fullscreen   Снять экран целиком\n"
    "  --background   Ждать Shift + Super + S\n"
    "  --settings     Настройки оформления и OCR\n"
    "  --quit         Завершить программу\n"
    "  --version      Показать версию\n";

void editor_notice(GtkWindow *window, const char *message)
{
    GtkWidget *dialog = gtk_message_dialog_new(window,
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_WARNING, GTK_BUTTONS_CLOSE, "%s", message);
    gtk_window_set_title(GTK_WINDOW(dialog), "Фотограф");
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

void editor_open(GdkPixbuf *image)
{
    editor = editor_create(image);
    gtk_window_set_application(GTK_WINDOW(editor), app);
    g_signal_connect(editor, "destroy", G_CALLBACK(gtk_widget_destroyed), &editor);
    gtk_widget_show_all(editor);
    gtk_window_present(GTK_WINDOW(editor));
}

void capture_finish(GdkPixbuf *result)
{
    pending = FALSE;
    if (result) {
        gtk_clipboard_set_image(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), result);
        if (editor) gtk_widget_destroy(editor);
        if (quick) preview_show(result);
        else editor_open(result);
        g_object_unref(result);
    } else if (editor) {
        gtk_widget_show_all(editor);
        gtk_window_present(GTK_WINDOW(editor));
    }
}

static gboolean start_after_hide(gpointer mode)
{
    capture_timer = 0;
    capture_start(GPOINTER_TO_INT(mode));
    return G_SOURCE_REMOVE;
}

static void begin_capture(Mode mode, gboolean from_hotkey)
{
    if (pending || gtk_grab_get_current()) return;
    pending = TRUE;
    quick = from_hotkey;
    gboolean had_preview = preview_close();
    if (had_preview || (editor && gtk_widget_get_visible(editor))) {
        if (editor) gtk_widget_hide(editor);
        gdk_display_sync(gdk_display_get_default());
        // Allow the window manager to repaint the exposed area.
        capture_timer = g_timeout_add(160, start_after_hide, GINT_TO_POINTER(mode));
    } else {
        capture_start(mode);
    }
}

void request_capture(Mode mode)
{
    begin_capture(mode, FALSE);
}

void quick_capture(void)
{
    begin_capture(LAST_MODE, TRUE);
}

static void resume_capture(GtkWidget *dialog, gpointer data)
{
    if (editor) gtk_widget_hide(editor);
    // Let Marco remove the dialog before capturing the desktop again.
    capture_timer = g_timeout_add(160, start_after_hide, GINT_TO_POINTER(LAST_MODE));
}

void show_settings(void)
{
    gboolean resume = capture_active();
    if (resume) capture_cancel();
    if (pending) return;
    preview_text_close();
    GtkWidget *dialog = settings_open(editor ? GTK_WINDOW(editor) : NULL);
    if (resume) {
        pending = TRUE;
        g_signal_connect(dialog, "destroy", G_CALLBACK(resume_capture), NULL);
    }
}

static void startup(GApplication *application, gpointer data)
{
    gtk_window_set_default_icon_name("photographer");
    settings_init();
    g_application_hold(application);
    shortcut_ok = hotkey_register();
}

static int command(GApplication *application, GApplicationCommandLine *line, gpointer data)
{
    int argc;
    g_auto(GStrv) argv = g_application_command_line_get_arguments(line, &argc);
    const char *option = argc == 1 ? "" : argv[1];
    if (g_str_equal(option, "--quit")) {
        g_application_quit(application);
        return 0;
    }
    if (g_str_equal(option, "--settings")) {
        show_settings();
        return 0;
    }
    if (!shortcut_ok) {
        shortcut_ok = hotkey_register();
        if (!shortcut_ok) {
            const char *warning = "Не удалось назначить Shift + Win + S. Освободите сочетание "
                                  "в настройках клавиатуры или назначьте его команде photographer.";
            g_application_command_line_printerr(line, "%s\n", warning);
            if (!g_str_equal(option, "--background")) editor_notice(NULL, warning);
            else {
                if (!editor && !pending) g_application_quit(application);
                return 1;
            }
        }
    }
    if (!g_str_equal(option, "--background")) {
        Mode mode = LAST_MODE;
        if (g_str_equal(option, "--rectangle")) mode = RECTANGLE;
        if (g_str_equal(option, "--fullscreen")) mode = FULLSCREEN;
        if (g_str_equal(option, "--window")) mode = WINDOW;
        if (g_str_equal(option, "--freehand")) mode = FREEHAND;
        request_capture(mode);
    }
    return 0;
}

static void shutdown_app(GApplication *application, gpointer data)
{
    if (capture_timer) g_source_remove(capture_timer);
    preview_close();
    if (capture_active()) capture_cancel();
    if (editor) gtk_widget_destroy(editor);
    hotkey_unregister();
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    const char *options[] = {"--rectangle", "--freehand", "--window", "--fullscreen",
                             "--background", "--settings", "--quit", NULL};
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        g_print("photographer " VERSION "\n");
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        g_print("%s", help);
        return 0;
    }
    if (argc > 2 || (argc == 2 && !g_strv_contains(options, argv[1]))) {
        g_printerr("%s", help);
        return 2;
    }
    if (!g_strcmp0(g_getenv("XDG_SESSION_TYPE"), "wayland")) {
        g_printerr("Для захвата экрана требуется сеанс X11.\n");
        return 1;
    }
    // Xlib frame geometry, root pixbufs and input coordinates must share pixel units.
    g_setenv("GDK_SCALE", "1", TRUE);
    gdk_set_allowed_backends("x11");
    g_set_application_name("Фотограф");
    app = gtk_application_new("io.github.dartvaiderlord.Photographer",
                              G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app, "startup", G_CALLBACK(startup), NULL);
    g_signal_connect(app, "command-line", G_CALLBACK(command), NULL);
    g_signal_connect(app, "shutdown", G_CALLBACK(shutdown_app), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
