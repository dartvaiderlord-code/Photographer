#include "photo.h"

static void test_bounds(void)
{
    GdkRectangle area = selection_bounds((Point){91.5, 65}, (Point){4.5, 0}, 100, 100);
    g_assert_cmpint(area.x, ==, 4);
    g_assert_cmpint(area.y, ==, 0);
    g_assert_cmpint(area.width, ==, 88);
    g_assert_cmpint(area.height, ==, 65);
    area = selection_bounds((Point){-4, -10}, (Point){150, 200}, 100, 60);
    g_assert_cmpint(area.width, ==, 100);
    g_assert_cmpint(area.height, ==, 60);
    area = selection_bounds((Point){11, 12}, (Point){11, 12}, 100, 60);
    g_assert_cmpint(area.width, ==, 0);
    g_assert_cmpint(area.height, ==, 0);
}

static guchar *pixel(GdkPixbuf *image, int x, int y)
{
    return gdk_pixbuf_get_pixels(image) + y*gdk_pixbuf_get_rowstride(image)
           + x*gdk_pixbuf_get_n_channels(image);
}

static void test_rectangle(void)
{
    g_autoptr(GdkPixbuf) image = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 32, 24);
    gdk_pixbuf_fill(image, 0x224466ff);
    GdkRectangle bounds = {28, 17, 100, 50};
    g_autoptr(GdkPixbuf) crop = selection_crop(image, bounds, NULL);
    g_assert_cmpint(gdk_pixbuf_get_width(crop), ==, 4);
    g_assert_cmpint(gdk_pixbuf_get_height(crop), ==, 7);
    gdk_pixbuf_fill(image, 0);
    g_assert_cmpint(pixel(crop, 0, 0)[1], ==, 0x44);
    g_assert_null(selection_crop(image, (GdkRectangle){40, 0, 5, 5}, NULL));
}

static void test_freehand(void)
{
    g_autoptr(GdkPixbuf) image = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 90, 90);
    gdk_pixbuf_fill(image, 0x3f568aff);
    pixel(image, 15, 25)[0] = 0xff;
    GdkRectangle bounds = {10, 20, 50, 50};
    g_autoptr(GArray) path = g_array_new(FALSE, FALSE, sizeof(Point));
    Point triangle[] = {{10,20}, {60,20}, {10,70}};
    g_array_append_vals(path, triangle, 3);
    g_autoptr(GdkPixbuf) crop = selection_crop(image, bounds, path);
    g_assert_true(gdk_pixbuf_get_has_alpha(crop));
    g_assert_cmpint(pixel(crop, 5, 5)[3], ==, 255);
    g_assert_cmpint(pixel(crop, 5, 5)[0], ==, 255);
    g_assert_cmpint(pixel(crop, 6, 6)[0], ==, 0x3f);
    g_assert_cmpint(pixel(crop, 45, 45)[3], ==, 0);
    g_assert_cmpint(pixel(crop, 45, 45)[0], ==, 0);
    g_array_set_size(path, 2);
    g_assert_null(selection_crop(image, bounds, path));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/image/bounds", test_bounds);
    g_test_add_func("/image/rectangle", test_rectangle);
    g_test_add_func("/image/freehand", test_freehand);
    return g_test_run();
}
