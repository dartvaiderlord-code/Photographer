#pragma once

#include "photo.h"

typedef struct TextLayer TextLayer;

TextLayer *text_layer_new(GtkWidget *canvas, GtkWidget *status, GtkWidget *copy);
void text_layer_free(TextLayer *layer);
void text_layer_show(TextLayer *layer, GdkPixbuf *source);
void text_layer_hide(TextLayer *layer);
void text_layer_draw(TextLayer *layer, cairo_t *cr, double zoom);
void text_layer_press(TextLayer *layer, Point p);
void text_layer_drag(TextLayer *layer, Point p);
void text_layer_release(TextLayer *layer);
void text_layer_menu(TextLayer *layer, Point p, GdkEventButton *event, GtkWidget *toggle);
gboolean text_layer_key(TextLayer *layer, const GdkEventKey *event);
void text_layer_copy(TextLayer *layer);
void text_layer_select_all(TextLayer *layer);
