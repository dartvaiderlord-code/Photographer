#pragma once

#include <gtk/gtk.h>

typedef struct {
    GdkRectangle bounds;
    int start, end; // GtkTextBuffer character offsets, not UTF-8 byte offsets.
} OcrWord;

typedef struct {
    char *text;
    GArray *words;
} OcrResult;

OcrResult *ocr_parse(const char *tsv, int scale);
void ocr_result_free(OcrResult *result);
void ocr_start(GdkPixbuf *source, GCancellable *cancel, GAsyncReadyCallback callback, gpointer data);
OcrResult *ocr_finish(GAsyncResult *result, GError **error);
