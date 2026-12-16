#include "ocr.h"

void ocr_result_free(OcrResult *result)
{
    g_free(result->text);
    g_array_unref(result->words);
    g_free(result);
}

OcrResult *ocr_parse(const char *tsv, int scale)
{
    OcrResult *result = g_new0(OcrResult, 1);
    result->words = g_array_new(FALSE, FALSE, sizeof(OcrWord));
    GString *text = g_string_new(NULL);
    g_auto(GStrv) rows = g_strsplit(tsv, "\n", -1);
    int offset = 0;
    for (int i = 0; rows[i]; i++) {
        if (!g_str_has_prefix(rows[i], "5\t")) continue;
        g_auto(GStrv) cols = g_strsplit(rows[i], "\t", 12);
        if (g_strv_length(cols) != 12 || !g_utf8_validate(cols[11], -1, NULL)) continue;
        const char *word = g_strstrip(cols[11]);
        if (!*word) continue;
        int pos[4];
        gboolean valid = TRUE;
        for (int j = 0; j < 4; j++) {
            guint64 value;
            if (!g_ascii_string_to_unsigned(cols[6+j], 10, 0, G_MAXINT/4, &value, NULL)) {
                valid = FALSE;
                break;
            }
            pos[j] = value;
        }
        if (!valid || !pos[2] || !pos[3]) continue;
        if (offset > 0) {
            // Tesseract numbers words from 1 on each line, including sparse blocks.
            g_string_append_c(text, g_str_equal(cols[5], "1") ? '\n' : ' ');
            offset++;
        }
        GdkRectangle bounds = {pos[0]/scale, pos[1]/scale,
            (pos[2]+scale-1)/scale, (pos[3]+scale-1)/scale};
        OcrWord box = {bounds, offset, offset + g_utf8_strlen(word, -1)};
        g_array_append_val(result->words, box);
        g_string_append(text, word);
        offset = box.end;
    }
    result->text = g_string_free(text, FALSE);
    return result;
}

// PGM can be streamed straight to Tesseract without files or PNG compression.
// Composite transparent pixels on white so a freehand crop has a clean margin.
static GBytes *grayscale(GdkPixbuf *source, int scale)
{
    int w = gdk_pixbuf_get_width(source) * scale, h = gdk_pixbuf_get_height(source) * scale;
    g_autoptr(GdkPixbuf) enlarged = NULL;
    if (scale > 1) {
        enlarged = gdk_pixbuf_scale_simple(source, w, h, GDK_INTERP_BILINEAR);
        source = enlarged;
    }
    int stride = gdk_pixbuf_get_rowstride(source), channels = gdk_pixbuf_get_n_channels(source);
    const guchar *pixels = gdk_pixbuf_read_pixels(source);
    gsize length = (gsize)w * h;
    guchar *data = g_malloc(length + 64);
    int header = g_snprintf((char *)data, 64, "P5\n%d %d\n255\n", w, h);
    guchar *out = data + header;
    for (int y = 0; y < h; y++) {
        const guchar *p = pixels + (gsize)y * stride;
        for (int x = 0; x < w; x++, p += channels) {
            int gray = (77*p[0] + 150*p[1] + 29*p[2]) >> 8;
            *out++ = channels == 4 ? 255 - (255-gray)*p[3]/255 : gray;
        }
    }
    return g_bytes_new_take(data, header + length);
}

static void stop_engine(GCancellable *cancel, gpointer process)
{
    g_subprocess_force_exit(G_SUBPROCESS(process));
}

static void recognize(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    if (g_task_return_error_if_cancelled(task)) return;
    int w = gdk_pixbuf_get_width(source), h = gdk_pixbuf_get_height(source);
    int scale = (gsize)w*h <= 1500000 && MAX(w, h) <= 4000 ? 2 : 1;
    g_autoptr(GBytes) input = grayscale(source, scale);
    if (g_task_return_error_if_cancelled(task)) return;

    g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    g_subprocess_launcher_setenv(launcher, "OMP_THREAD_LIMIT", "2", TRUE);
    g_autoptr(GError) error = NULL;
    g_autoptr(GSubprocess) process = g_subprocess_launcher_spawn(launcher, &error,
        "tesseract", "stdin", "stdout", "-l", "rus+eng", "--psm", "11",
        "-c", "tessedit_create_tsv=1", NULL);
    if (!process) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
                                "Не удалось запустить Tesseract. Проверьте установку пакета tesseract.");
        return;
    }
    gulong handler = g_cancellable_connect(cancel, G_CALLBACK(stop_engine), process, NULL);
    g_autoptr(GBytes) output = NULL;
    gboolean ok = g_subprocess_communicate(process, input, cancel, &output, NULL, &error);
    g_cancellable_disconnect(cancel, handler);
    if (g_task_return_error_if_cancelled(task)) return;
    if (!ok || !g_subprocess_get_successful(process)) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
            "Ошибка OCR. Проверьте пакеты tesseract-langpack-ru и tesseract-langpack-en.");
        return;
    }
    gsize size;
    const char *bytes = g_bytes_get_data(output, &size);
    g_autofree char *tsv = size ? g_strndup(bytes, size) : g_strdup("");
    g_task_return_pointer(task, ocr_parse(tsv, scale), (GDestroyNotify)ocr_result_free);
}

void ocr_start(GdkPixbuf *source, GCancellable *cancel, GAsyncReadyCallback callback, gpointer data)
{
    g_autoptr(GTask) task = g_task_new(source, cancel, callback, data);
    g_task_run_in_thread(task, recognize);
}

OcrResult *ocr_finish(GAsyncResult *result, GError **error)
{
    return g_task_propagate_pointer(G_TASK(result), error);
}
