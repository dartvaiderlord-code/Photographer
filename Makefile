CC ?= cc
PKGS = gtk+-3.0 gdk-x11-3.0 x11 xcomposite
CPPFLAGS += $(shell pkg-config --cflags $(PKGS)) -Isrc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Wformat=2 -Wno-unused-parameter
LDLIBS += $(shell pkg-config --libs $(PKGS)) -lm
PREFIX ?= /usr
SYSCONFDIR ?= /etc
SOURCES = src/main.c src/x11.c src/capture.c src/image.c src/editor.c src/drawing.c src/preview.c src/ocr.c src/text-layer.c src/settings.c src/shortcuts.c src/keys-dialog.c
OBJECTS = $(SOURCES:src/%.c=build/%.o)

.PHONY: all clean check integration install
all: build/photographer

build:
	mkdir -p $@

build/%.o: src/%.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d)

build/photographer: $(OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

build/test-image: tests/test-image.c build/image.o build/ocr.o | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

build/document: tests/document.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

check: build/photographer build/test-image
	build/test-image
	desktop-file-validate data/*.desktop
	build/photographer --version

integration: all build/document
	tests/integration.sh

install: all
	install -Dm755 build/photographer $(DESTDIR)$(PREFIX)/bin/photographer
	install -Dm644 data/photographer.desktop $(DESTDIR)$(PREFIX)/share/applications/photographer.desktop
	install -Dm644 data/photographer-autostart.desktop $(DESTDIR)$(SYSCONFDIR)/xdg/autostart/photographer.desktop
	install -Dm644 data/photographer.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/photographer.svg

clean:
	rm -rf build
