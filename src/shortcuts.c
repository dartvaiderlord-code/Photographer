#include "photo.h"
#include "shortcuts.h"
#include <gdk/gdkx.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <string.h>

typedef struct {
    guint code, mods;
} Binding;

typedef struct {
    const char *name, *title;
    guint mods, key;
    const char *position;
} Action;

static const Action actions[SC_COUNT] = {
    [SC_CAPTURE]     = {"capture", "Панель захвата", ShiftMask | Mod4Mask, XK_s, "AC02"},
    [SC_RECTANGLE]   = {"rectangle", "Прямоугольная область", 0, 0, NULL},
    [SC_FREEHAND]    = {"freehand", "Произвольный контур", 0, 0, NULL},
    [SC_WINDOW]      = {"window", "Выбрать окно", 0, 0, NULL},
    [SC_SCREEN]      = {"fullscreen", "Снять весь экран", 0, 0, NULL},
    [SC_NEW]         = {"new", "Новый снимок", ControlMask, XK_n, "AB06"},
    [SC_COPY]        = {"copy", "Копировать снимок или текст", ControlMask, XK_c, "AB03"},
    [SC_SAVE]        = {"save", "Сохранить PNG", ControlMask, XK_s, "AC02"},
    [SC_OCR]         = {"ocr", "Распознать текст (OCR)", ControlMask, XK_t, "AD05"},
    [SC_SELECT_ALL]  = {"select-all", "Выделить весь текст", ControlMask, XK_a, "AC01"},
    [SC_UNDO]        = {"undo", "Отменить действие", ControlMask, XK_z, "AB01"},
    [SC_REDO]        = {"redo", "Повторить действие", ControlMask, XK_y, "AD06"},
    [SC_REDO_ALT]    = {"redo-alt", "Повторить (второй вариант)", ControlMask | ShiftMask, XK_z, "AB01"},
    [SC_PEN]         = {"pen", "Перо", 0, 0, NULL},
    [SC_MARKER]      = {"marker", "Маркер", 0, 0, NULL},
    [SC_ARROW]       = {"arrow", "Стрелка", 0, 0, NULL},
    [SC_CIRCLE]      = {"circle", "Круг", 0, 0, NULL},
    [SC_QUIT]        = {"quit", "Завершить программу", ControlMask, XK_q, "AD01"},
    [SC_SETTINGS]    = {"settings", "Настройки", ControlMask, XK_comma, "AB08"},
    [SC_PICK_RECT]   = {"pick-rectangle", "Область", 0, XK_1, NULL},
    [SC_PICK_FREE]   = {"pick-freehand", "Контур", 0, XK_2, NULL},
    [SC_PICK_WINDOW] = {"pick-window", "Окно", 0, XK_3, NULL},
    [SC_PICK_SCREEN] = {"pick-fullscreen", "Экран", 0, XK_4, NULL},
    [SC_NEXT]        = {"next", "Следующий режим", 0, XK_Tab, NULL},
    [SC_HIDE]        = {"hide", "Скрыть или показать панель", 0, XK_space, NULL}
};

#define MODS (ShiftMask | ControlMask | Mod1Mask | Mod4Mask)
#define GLOBAL_COUNT SC_NEW

static Binding keys[SC_COUNT], defaults[SC_COUNT];
static gboolean registered[GLOBAL_COUNT];
static guint locks[8], n_locks;
static Display *dpy;

static gboolean equal(Binding a, Binding b)
{
    return a.code == b.code && a.mods == b.mods;
}

static Binding from_event(guint code, guint state)
{
    return (Binding){code, state & MODS};
}

const char *shortcut_title(Shortcut action)
{
    return actions[action].title;
}

static guint symbol(guint code)
{
    return XkbKeycodeToKeysym(dpy, code, 0, 0);
}

static char *format_key(Binding key)
{
    if (!key.code) return NULL;
    guint sym = symbol(key.code);
    g_autofree char *name = NULL;
    if (sym == XK_Print) name = g_strdup("Print Screen");
    else if (sym == XK_space) name = g_strdup("Пробел");
    else if (sym == NoSymbol) name = g_strdup_printf("Клавиша %u", key.code);
    else name = gtk_accelerator_get_label(sym, 0);
    return g_strconcat(key.mods & ControlMask ? "Ctrl + " : "",
                       key.mods & Mod1Mask ? "Alt + " : "",
                       key.mods & ShiftMask ? "Shift + " : "",
                       key.mods & Mod4Mask ? "Win + " : "", name, NULL);
}

char *shortcut_label(Shortcut action)
{
    return format_key(keys[action]);
}

Shortcut shortcut_match(const GdkEventKey *event, gboolean capture)
{
    if (event->is_modifier || (event->state & Mod5Mask)) return SC_COUNT;
    Binding key = from_event(event->hardware_keycode, event->state);
    // Settings is available from both the capture bar and the editor.
    for (Shortcut i = capture ? SC_SETTINGS : SC_NEW; i <= (capture ? SC_HIDE : SC_SETTINGS); i++)
        if (key.code && equal(keys[i], key)) return i;
    return SC_COUNT;
}

static GdkFilterReturn key_event(GdkXEvent *raw, GdkEvent *event, gpointer data)
{
    XEvent *x = raw;
    if (x->type != KeyPress || x->xkey.window != DefaultRootWindow(dpy))
        return GDK_FILTER_CONTINUE;
    static const Mode modes[GLOBAL_COUNT] = {
        [SC_CAPTURE] = LAST_MODE, [SC_RECTANGLE] = RECTANGLE, [SC_FREEHAND] = FREEHAND,
        [SC_WINDOW] = WINDOW, [SC_SCREEN] = FULLSCREEN
    };
    Binding key = from_event(x->xkey.keycode, x->xkey.state);
    for (Shortcut i = 0; i < GLOBAL_COUNT; i++) {
        if (!registered[i] || !equal(keys[i], key)) continue;
        // Release the core grab before the selection overlay grabs the XI2 seat.
        XUngrabKeyboard(dpy, CurrentTime);
        quick_capture(modes[i]);
        return GDK_FILTER_REMOVE;
    }
    return GDK_FILTER_CONTINUE;
}

static void ungrab(Binding key)
{
    for (guint i = 0; i < n_locks; i++)
        XUngrabKey(dpy, key.code, key.mods | locks[i], DefaultRootWindow(dpy));
}

static gboolean grab(Binding key)
{
    GdkDisplay *display = gdk_display_get_default();
    gdk_x11_display_error_trap_push(display);
    for (guint i = 0; i < n_locks; i++)
        XGrabKey(dpy, key.code, key.mods | locks[i], DefaultRootWindow(dpy),
                 False, GrabModeAsync, GrabModeAsync);
    if (!gdk_x11_display_error_trap_pop(display)) return TRUE;
    // A competing client can own just one of the lock combinations.
    ungrab(key);
    return FALSE;
}

static char *conflict_message(Binding key)
{
    g_autofree char *label = format_key(key);
    return g_strdup_printf("Не удалось назначить %s. Возможно, сочетание занято другой программой.", label);
}

gboolean shortcut_unavailable(Shortcut action)
{
    return action < GLOBAL_COUNT && keys[action].code && !registered[action];
}

char *shortcuts_retry(void)
{
    char *warning = NULL;
    for (Shortcut i = 0; i < GLOBAL_COUNT; ++i) {
        if (!shortcut_unavailable(i)) continue;
        registered[i] = grab(keys[i]);
        if (!registered[i] && !warning) warning = conflict_message(keys[i]);
    }
    return warning;
}

void shortcuts_shutdown(void)
{
    gdk_window_remove_filter(NULL, key_event, NULL);
    for (Shortcut i = 0; i < GLOBAL_COUNT; i++)
        if (registered[i]) ungrab(keys[i]);
}

static gboolean valid(Shortcut action, Binding key)
{
    if (!key.code) return key.mods == 0;
    if (key.code < 8 || key.code > 255 || (key.mods & ~MODS)) return FALSE;
    guint sym = symbol(key.code);
    if (sym == XK_Escape || sym == XK_BackSpace || sym == NoSymbol ||
        IsModifierKey(sym) || sym == XK_Num_Lock || sym == XK_Scroll_Lock) return FALSE;
    if (action < GLOBAL_COUNT && !(key.mods & (ControlMask | Mod1Mask | Mod4Mask))) {
        // Keep ordinary typing and navigation available to other applications.
        return (sym >= XK_F1 && sym <= XK_F35) || sym == XK_Print ||
               sym == XK_Pause || sym == XK_Insert || sym >= 0x1008ff00;
    }
    if (action >= SC_SETTINGS && (sym == XK_Return || sym == XK_KP_Enter)) return FALSE;
    return TRUE;
}

static Shortcut duplicate(Shortcut action, Binding key)
{
    if (key.code) {
        for (Shortcut i = 0; i < SC_COUNT; i++) {
            if (i == action) continue;
            // Local actions in different windows can share a binding.
            if ((i >= SC_NEW && i < SC_SETTINGS && action > SC_SETTINGS) ||
                (action >= SC_NEW && action < SC_SETTINGS && i > SC_SETTINGS)) continue;
            if (equal(key, keys[i])) return i;
        }
    }
    return SC_COUNT;
}

char *shortcut_assign(Shortcut action, const GdkEventKey *event)
{
    Binding key = from_event(event->hardware_keycode, event->state);
    if (event->keyval == XK_BackSpace) key = (Binding){0};
    else if ((event->state & Mod5Mask) || !valid(action, key))
        return g_strdup(action < GLOBAL_COUNT
            ? "Выберите Print Screen, F-клавишу или сочетание с Ctrl, Alt или Win."
            : "Эта клавиша зарезервирована. Выберите другую.");
    Shortcut other = duplicate(action, key);
    if (other != SC_COUNT)
        return g_strdup_printf("Уже используется для действия «%s».", shortcut_title(other));
    if (equal(key, keys[action]) && !shortcut_unavailable(action)) return NULL;
    if (action < GLOBAL_COUNT) {
        // Acquire the replacement first. On error the old shortcut still works.
        if (key.code && !grab(key)) return conflict_message(key);
        if (registered[action]) ungrab(keys[action]);
        registered[action] = key.code != 0;
    } else if (action <= SC_SETTINGS && key.code) {
        // A system shortcut would never reach the editor. Only test for
        // conflicts here, never keep a passive grab for an editor action.
        if (!grab(key)) return conflict_message(key);
        ungrab(key);
    }
    keys[action] = key;
    return NULL;
}

char *shortcuts_reset(void)
{
    // Only the capture panel has a global binding by default. It may now
    // belong to a different capture action in this same process.
    Binding key = defaults[SC_CAPTURE];
    gboolean held = FALSE;
    for (Shortcut i = 0; i < GLOBAL_COUNT; i++)
        if (registered[i] && equal(keys[i], key)) held = TRUE;
    if (key.code && !held && !grab(key)) return conflict_message(key);
    for (Shortcut i = 0; i < GLOBAL_COUNT; i++) {
        if (registered[i] && !equal(keys[i], key)) ungrab(keys[i]);
        registered[i] = FALSE;
    }
    registered[SC_CAPTURE] = key.code != 0;
    memcpy(keys, defaults, sizeof keys);
    return NULL;
}

void shortcuts_save(GKeyFile *file)
{
    for (Shortcut i = 0; i < SC_COUNT; i++) {
        if (equal(keys[i], defaults[i])) continue;
        gint pair[] = {keys[i].code, keys[i].mods};
        g_key_file_set_integer_list(file, "Shortcuts", actions[i].name, pair, 2);
    }
}

void shortcuts_init(GKeyFile *file)
{
    dpy = GDK_DISPLAY_XDISPLAY(gdk_display_get_default());
    guint masks[] = {LockMask, XkbKeysymToModifiers(dpy, XK_Num_Lock),
                     XkbKeysymToModifiers(dpy, XK_Scroll_Lock)};
    n_locks = 1;
    for (guint i = 0; i < G_N_ELEMENTS(masks); i++) {
        if (!masks[i] || (masks[i] & (MODS | locks[n_locks-1]))) continue;
        for (guint j = 0; j < n_locks; j++) locks[n_locks+j] = locks[j] | masks[i];
        n_locks *= 2;
    }
    // With no Latin layout, e.g. Russian only, comma may be a shifted
    // punctuation key. Use XKB key positions for the usual QWERTY defaults.
    XkbDescPtr kb = XKeysymToKeycode(dpy, XK_s) ? NULL :
        XkbGetKeyboard(dpy, XkbAllComponentsMask, XkbUseCoreKbd);
    for (Shortcut i = 0; i < SC_COUNT; i++) {
        const Action *a = &actions[i];
        guint code = a->key ? XKeysymToKeycode(dpy, a->key) : 0;
        if (a->position && kb && kb->names && kb->names->keys) {
            for (int j = kb->min_key_code; j <= kb->max_key_code; j++) {
                if (!memcmp(kb->names->keys[j].name, a->position, 4)) {
                    code = j;
                    break;
                }
            }
        }
        defaults[i] = (Binding){code, code ? a->mods : 0};
        keys[i] = defaults[i];
        gsize count = 0;
        g_autofree gint *pair = g_key_file_get_integer_list(file, "Shortcuts", a->name, &count, NULL);
        if (pair && count == 2) {
            Binding saved = {pair[0], pair[1]};
            if (valid(i, saved)) keys[i] = saved;
        }
    }
    if (kb) XkbFreeKeyboard(kb, XkbAllComponentsMask, True);
    // Validate only after all assignments are loaded, allowing key swaps.
    for (Shortcut i = 0; i < SC_COUNT; i++)
        if (duplicate(i, keys[i]) != SC_COUNT) keys[i] = (Binding){0};
    gdk_window_add_filter(NULL, key_event, NULL);
}
