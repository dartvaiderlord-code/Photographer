#include "photo.h"
#include <gdk/gdkx.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/extensions/Xcomposite.h>
#include <cairo-xlib.h>

static KeyCode shortcut;
static unsigned modifiers[8];
static int n_modifiers;

static GdkFilterReturn key_event(GdkXEvent *raw, GdkEvent *event, gpointer data)
{
    XEvent *x = raw;
    if (x->type == KeyPress && x->xkey.keycode == shortcut &&
        x->xkey.window == DefaultRootWindow(x->xkey.display)) {
        // Release the core XGrabKey grab before GDK requests its XI2 seat grab.
        XUngrabKeyboard(x->xkey.display, CurrentTime);
        quick_capture();
        return GDK_FILTER_REMOVE;
    }
    return GDK_FILTER_CONTINUE;
}

// Bind a keycode, not the translated text ("ы" on the Russian layout).
static KeyCode s_key(Display *dpy)
{
    KeyCode key = XKeysymToKeycode(dpy, XK_s);
    if (key) return key;
    XkbDescPtr kb = XkbGetKeyboard(dpy, XkbAllComponentsMask, XkbUseCoreKbd);
    if (kb && kb->names && kb->names->keys) {
        for (int i = kb->min_key_code; i <= kb->max_key_code; i++) {
            if (!memcmp(kb->names->keys[i].name, "AC02", 4)) {
                key = i;
                break;
            }
        }
    }
    if (kb) XkbFreeKeyboard(kb, XkbAllComponentsMask, True);
    return key;
}

void hotkey_unregister(void)
{
    if (!shortcut) return;
    Display *dpy = GDK_DISPLAY_XDISPLAY(gdk_display_get_default());
    gdk_window_remove_filter(NULL, key_event, NULL);
    for (int i = 0; i < n_modifiers; i++)
        XUngrabKey(dpy, shortcut, modifiers[i], DefaultRootWindow(dpy));
    shortcut = 0;
    n_modifiers = 0;
}

gboolean hotkey_register(void)
{
    GdkDisplay *display = gdk_display_get_default();
    Display *dpy = GDK_DISPLAY_XDISPLAY(display);
    shortcut = s_key(dpy);
    if (!shortcut) return FALSE;

    unsigned locks[] = {LockMask, XkbKeysymToModifiers(dpy, XK_Num_Lock),
                        XkbKeysymToModifiers(dpy, XK_Scroll_Lock)};
    modifiers[0] = ShiftMask | Mod4Mask;
    n_modifiers = 1;
    for (guint i = 0; i < G_N_ELEMENTS(locks); ++i) {
        if (!locks[i] || (modifiers[n_modifiers-1] & locks[i])) continue;
        for (int j = 0; j < n_modifiers; j++)
            modifiers[n_modifiers + j] = modifiers[j] | locks[i];
        n_modifiers *= 2;
    }
    gdk_window_add_filter(NULL, key_event, NULL);
    gdk_x11_display_error_trap_push(display);
    for (int i = 0; i < n_modifiers; i++)
        XGrabKey(dpy, shortcut, modifiers[i], DefaultRootWindow(dpy),
                 False, GrabModeAsync, GrabModeAsync);
    if (gdk_x11_display_error_trap_pop(display)) {
        hotkey_unregister();
        return FALSE;
    }
    return TRUE;
}

static Window top_frame(Display *dpy, Window window)
{
    Window root, parent, *children;
    unsigned count;
    while (XQueryTree(dpy, window, &root, &parent, &children, &count)) {
        XFree(children);
        if (!parent || parent == root) break;
        window = parent;
    }
    return window;
}

static void add_target(GArray *targets, Display *dpy, Window frame, Window client)
{
    XWindowAttributes attr;
    if (!XGetWindowAttributes(dpy, frame, &attr) || attr.map_state != IsViewable ||
        attr.class == InputOnly || attr.override_redirect) return;
    Target target = {frame, client, {attr.x + attr.border_width, attr.y + attr.border_width,
                                     attr.width, attr.height}, 0, 0};
    // Marco enlarges the frame with invisible resize handles. EWMH reports
    // only the visible borders, relative to the application's client area.
    Atom type, extents = XInternAtom(dpy, "_NET_FRAME_EXTENTS", False);
    int format;
    unsigned long count, remaining;
    unsigned char *data = NULL;
    if (frame != client && XGetWindowProperty(dpy, client, extents, 0, 4, False,
            XA_CARDINAL, &type, &format, &count, &remaining, &data) == Success &&
            type == XA_CARDINAL && format == 32 && count == 4) {
        unsigned long *edges = (unsigned long *)data;
        Window child;
        int x, y;
        XWindowAttributes inner;
        if (XTranslateCoordinates(dpy, client, frame, 0, 0, &x, &y, &child) &&
            XGetWindowAttributes(dpy, client, &inner) &&
            edges[0] + edges[1] <= (unsigned)attr.width &&
            edges[2] + edges[3] <= (unsigned)attr.height) {
            GdkRectangle visible = {target.bounds.x + x - (int)edges[0],
                target.bounds.y + y - (int)edges[2], inner.width + (int)(edges[0]+edges[1]),
                inner.height + (int)(edges[2]+edges[3])};
            if (gdk_rectangle_intersect(&target.bounds, &visible, &visible)) {
                target.inset_x = visible.x - target.bounds.x;
                target.inset_y = visible.y - target.bounds.y;
                target.bounds = visible;
            }
        }
    }
    XFree(data);
    g_array_append_val(targets, target);
}

GArray *window_targets(void)
{
    GdkDisplay *display = gdk_display_get_default();
    Display *dpy = GDK_DISPLAY_XDISPLAY(display);
    GArray *targets = g_array_new(FALSE, FALSE, sizeof(Target));
    // Keep Z order from bottom to top. Other clients can disappear mid-query.
    gdk_x11_display_error_trap_push(display);
    GList *stack = gdk_screen_get_window_stack(gdk_screen_get_default());
    if (stack) {
        for (GList *link = stack; link; link = link->next) {
            GdkWindow *w = link->data;
            GdkWindowTypeHint hint = gdk_window_get_type_hint(w);
            if (hint == GDK_WINDOW_TYPE_HINT_DOCK || hint == GDK_WINDOW_TYPE_HINT_DESKTOP)
                continue;
            Window client = GDK_WINDOW_XID(w);
            XWindowAttributes attr;
            if (XGetWindowAttributes(dpy, client, &attr) && attr.map_state == IsViewable)
                add_target(targets, dpy, top_frame(dpy, client), client);
        }
        g_list_free_full(stack, g_object_unref);
    } else {
        Window root, parent, *children;
        unsigned count;
        if (XQueryTree(dpy, DefaultRootWindow(dpy), &root, &parent, &children, &count)) {
            for (unsigned i = 0; i < count; i++) add_target(targets, dpy, children[i], children[i]);
            XFree(children);
        }
    }
    gdk_x11_display_error_trap_pop_ignored(display);
    return targets;
}

// A compositor keeps a separate pixmap even for obscured parts of a window.
GdkPixbuf *window_snapshot(const Target *target)
{
    GdkDisplay *display = gdk_display_get_default();
    Display *dpy = GDK_DISPLAY_XDISPLAY(display);
    if (!gdk_screen_is_composited(gdk_screen_get_default())) return NULL;
    XWindowAttributes attr;
    gdk_x11_display_error_trap_push(display);
    Status ok = XGetWindowAttributes(dpy, target->frame, &attr);
    Pixmap map = ok ? XCompositeNameWindowPixmap(dpy, target->frame) : None;
    if (gdk_x11_display_error_trap_pop(display) || !map) return NULL;
    cairo_surface_t *surface = cairo_xlib_surface_create(dpy, map, attr.visual, attr.width, attr.height);
    GdkPixbuf *image = gdk_pixbuf_get_from_surface(surface, target->inset_x, target->inset_y,
                                                   target->bounds.width, target->bounds.height);
    cairo_surface_destroy(surface);
    XFreePixmap(dpy, map);
    return image;
}

void window_activate(const Target *target)
{
    GdkDisplay *display = gdk_display_get_default();
    Display *dpy = GDK_DISPLAY_XDISPLAY(display);
    gdk_x11_display_error_trap_push(display);
    if (gdk_x11_screen_supports_net_wm_hint(gdk_screen_get_default(),
                                           gdk_atom_intern_static_string("_NET_ACTIVE_WINDOW"))) {
        XEvent event = {0};
        event.xclient.type = ClientMessage;
        event.xclient.window = target->client;
        event.xclient.message_type = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = 2;
        event.xclient.data.l[1] = gtk_get_current_event_time();
        XSendEvent(dpy, DefaultRootWindow(dpy), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &event);
    } else {
        XRaiseWindow(dpy, target->frame);
    }
    gdk_x11_display_error_trap_pop_ignored(display);
    gdk_display_flush(display);
}
