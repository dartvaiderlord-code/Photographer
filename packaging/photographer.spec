Name: photographer
Version: 1.3.0
Release: alt1
Summary: Fast selection and annotation of screenshots on X11
Summary(ru_RU.UTF-8): Снимки экрана и пометки на них в сеансе X11
License: MIT
Group: Graphics
Vendor: Photographer contributors
Packager: Photographer contributors <355518793+dartvaiderlord-code@users.noreply.github.com>
Url: https://github.com/dartvaiderlord-code/Photographer
Source: %name-%version.tar.gz
BuildRequires: gcc make pkg-config libgtk+3-devel libX11-devel libXcomposite-devel desktop-file-utils
Requires: tesseract >= 4.1.0, tesseract-langpack-ru, tesseract-langpack-en

%description
Photographer is a GTK 3 screenshot tool for X11. Capture the full desktop,
a window, a rectangle or a freehand region with Shift+Super+S. The image
is copied to the clipboard and can be annotated and saved as PNG.
Offline OCR supports Russian and English text selection and copying.

%description -l ru_RU.UTF-8
Фотограф снимает весь экран, окно, прямоугольную или произвольную область
по Shift+Win+S. Снимок сразу копируется в буфер обмена. В редакторе можно
добавить пометки и сохранить PNG. Режим OCR позволяет распознавать
и копировать русский и английский текст со снимка без подключения к сети.

%prep
%setup

%build
%make_build CFLAGS="%optflags -std=c11 -Wall -Wextra -Wformat=2 -Wno-unused-parameter"

%install
%makeinstall_std

%check
make check

%files
%doc README.md LICENSE
%_bindir/%name
%_desktopdir/%name.desktop
%_sysconfdir/xdg/autostart/%name.desktop
%_iconsdir/hicolor/scalable/apps/%name.svg

%changelog
* Wed Dec 16 2026 Photographer contributors <355518793+dartvaiderlord-code@users.noreply.github.com> 1.3.0-alt1
- Configure global, capture toolbar and editor keyboard shortcuts.
- Add a key recorder, conflict handling and a reset to default shortcuts.

* Wed Dec 16 2026 Photographer contributors <355518793+dartvaiderlord-code@users.noreply.github.com> 1.2.0-alt1
- Follow the system theme by default and add light and dark settings.
- Replace the OCR text pane with an optional popup showing the copied text.
- Compact the capture toolbar and place the settings gear before the close button.

* Wed Dec 16 2026 Photographer contributors <355518793+dartvaiderlord-code@users.noreply.github.com> 1.1.0-alt1
- Remember the selected capture mode across sessions.
- Add circle annotations and offline Russian and English text recognition.

* Wed Dec 16 2026 Photographer contributors <355518793+dartvaiderlord-code@users.noreply.github.com> 1.0.0-alt1
- Initial release for ALT p10.
