// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QColor>
#include <QFont>
#include <QString>
#include <vector>

/// Describes the areas of a hex view and their looks. Loaded from the same
/// XML files as in the original Bless.
struct HexLayout
{
    struct Area
    {
        enum Type { Offset, Separator, Hexadecimal, Decimal, Octal, Binary, Ascii };

        /// Colours for a kind of highlight; invalid ones come from the theme.
        struct Colors
        {
            QColor foreground;
            QColor background;
        };

        Type type = Hexadecimal;
        int fixedBytesPerRow = 0; ///< 0 if not fixed
        int grouping = 1;         ///< bytes between gaps
        int offsetBytes = 4;      ///< minimum length of the offsets
        bool uppercase = false;
        QFont font = defaultFont();

        // The first index is the parity of the row and the second that of the column.
        Colors normal[2][2] = {{{Qt::black, Qt::white}, {Qt::blue, Qt::white}},
                               {{Qt::black, Qt::white}, {Qt::blue, Qt::white}}};
        Colors selection[2];
        Colors patternMatch[2];

        /// Whether the area shows the bytes themselves.
        bool showsData() const { return type != Offset && type != Separator; }
        int digitsPerByte() const;
        /// Base of the numbers in the area; 0 for text.
        int base() const;
    };

    std::vector<Area> areas;
    QString path;

    /// Load a layout file. Throws Error.
    static HexLayout load(const QString &path);
    /// The layout used unless the user chooses another one.
    static QString defaultPath();
    /// Directory of the layouts that are part of the program.
    static QString builtInDir();
    /// Turn a path from the configuration into one that exists. Layouts of an
    /// original Bless that isn't installed any more are found among our own.
    static QString findFile(const QString &path);

    static QFont defaultFont();
    /// Parse a font description such as "Courier New, Mono Bold 12".
    static QFont parseFont(const QString &description);
    /// Parse a colour as X11 and GTK+ do.
    static QColor parseColor(const QString &name);
};
