# Bless in C++ and Qt

This is a port of the [Bless](https://github.com/afrantzis/bless) hex editor from C# and Gtk# to C++17 and Qt.
It needs neither Mono nor Gtk#. It has been tested on Linux with Qt 6.4 and Qt 5.15.

The program is called `bless-qt`, so it can be installed next to the original. It uses the same settings
directory (`~/.config/bless`), with the same preferences, recent files, session, export patterns and layouts.

## Building

On Debian, Ubuntu and Linux Mint, install the tools and Qt first:

    sudo apt install g++ cmake qt6-base-dev

If your system has no Qt 6, use `qtbase5-dev` instead of `qt6-base-dev`. Then, in this directory:

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j
    build/bless-qt

To install it in `/usr/local`, together with an entry in the applications menu:

    sudo cmake --install build

If both versions of Qt are there, Qt 6 is used. Add `-DBLESS_QT_VERSION=5` to the first command to use Qt 5.

## Making a package

For Debian, Ubuntu and Linux Mint, with `qtbase5-dev` installed:

    cmake -B build-deb -DCMAKE_BUILD_TYPE=Release -DBLESS_QT_VERSION=5
    cmake --build build-deb -j --target package

This makes `build-deb/bless-qt_<version>_amd64.deb`. It is made with Qt 5 because that works on more releases.

## Testing

    ctest --test-dir build --output-on-failure

The tests need no display, and don't touch your settings.

## Source code

- `src/core` has the parts that don't know about windows: the buffer with its undo history, saving,
  searching, exporting and settings.
- `src/gui` has the hex view, the main window, the bars and the dialogs.
- `resources` has the help text, the desktop file, the layouts, the font, the images and the default
  preferences. All but the first two are from the original.

## Differences from the original

- There are no plugins. What used to be plugins is built in.
- A file that is already open is not opened a second time; its tab is shown instead.
- Offsets above 4 GB are shown in full.
- Several bugs that could damage files or lose changes are gone, most of all in saving a file in place
  after bytes have been moved around in it.

## License

GNU General Public License, version 2 or later, like the original. Copyright 2004 - 2020 Alexandros Frantzis
and contributors. `resources/fonts/README.bless-courier` says where the font comes from.
