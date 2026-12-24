// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "HexLayout.h"

#include "Error.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QRegularExpression>
#include <QXmlStreamReader>

static QString tr(const char *text)
{
    return QCoreApplication::translate("HexLayout", text);
}

int HexLayout::Area::digitsPerByte() const
{
    switch (type) {
    case Hexadecimal: return 2;
    case Decimal:
    case Octal: return 3;
    case Binary: return 8;
    case Ascii: return 1;
    default: return 0;
    }
}

int HexLayout::Area::base() const
{
    switch (type) {
    case Offset:
    case Hexadecimal: return 16;
    case Decimal: return 10;
    case Octal: return 8;
    case Binary: return 2;
    default: return 0;
    }
}

QString HexLayout::builtInDir()
{
    return QStringLiteral(":/layouts");
}

QString HexLayout::defaultPath()
{
    return builtInDir() + QStringLiteral("/bless-default.layout");
}

QString HexLayout::findFile(const QString &path)
{
    if (!path.isEmpty()) {
        if (QFile::exists(path))
            return path;
        const QString builtIn = builtInDir() + QLatin1Char('/') + QFileInfo(path).fileName();
        if (QFile::exists(builtIn))
            return builtIn;
    }
    return defaultPath();
}

QFont HexLayout::defaultFont()
{
    static const QFont font = parseFont(QStringLiteral("BlessCourier, Courier 12"));
    return font;
}

QFont HexLayout::parseFont(const QString &description)
{
    static const int added = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/bless-courier.ttf"));
    Q_UNUSED(added)

    static const struct { const char *name; QFont::Weight weight; QFont::Style style; } words[] = {
        {"thin", QFont::Thin, QFont::StyleNormal},
        {"ultra-light", QFont::ExtraLight, QFont::StyleNormal},
        {"light", QFont::Light, QFont::StyleNormal},
        {"regular", QFont::Normal, QFont::StyleNormal},
        {"normal", QFont::Normal, QFont::StyleNormal},
        {"medium", QFont::Medium, QFont::StyleNormal},
        {"semi-bold", QFont::DemiBold, QFont::StyleNormal},
        {"bold", QFont::Bold, QFont::StyleNormal},
        {"ultra-bold", QFont::ExtraBold, QFont::StyleNormal},
        {"heavy", QFont::Black, QFont::StyleNormal},
        {"italic", QFont::Normal, QFont::StyleItalic},
        {"oblique", QFont::Normal, QFont::StyleOblique},
    };

    QFont font;
    font.setPointSizeF(12);
    font.setStyleHint(QFont::Monospace);

    // Families, separated by commas, then style words and finally the size.
    QStringList families = description.split(QLatin1Char(','));
    QStringList last = families.takeLast().simplified().split(QLatin1Char(' '));

    static const QRegularExpression size(QStringLiteral("^(\\d+(?:\\.\\d+)?)(px)?$"));
    const QRegularExpressionMatch match = size.match(last.last());
    if (match.hasMatch()) {
        const double n = match.captured(1).toDouble();
        if (n >= 1 && match.capturedLength(2) > 0)
            font.setPixelSize(qRound(n));
        else if (n >= 1)
            font.setPointSizeF(n);
        last.removeLast();
    }

    while (!last.isEmpty()) {
        bool known = false;
        for (const auto &word : words) {
            if (last.last().compare(QLatin1String(word.name), Qt::CaseInsensitive) != 0)
                continue;
            known = true;
            if (word.weight != QFont::Normal)
                font.setWeight(word.weight);
            if (word.style != QFont::StyleNormal)
                font.setStyle(word.style);
        }
        if (!known)
            break;
        last.removeLast();
    }

    families.append(last.join(QLatin1Char(' ')));
    QStringList names;
    for (const QString &family : families)
        if (!family.trimmed().isEmpty())
            names.append(family.trimmed());
    names.append(QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    font.setFamilies(names);
    return font;
}

QColor HexLayout::parseColor(const QString &name)
{
    const QString s = name.simplified().remove(QLatin1Char(' ')).toLower();

    // These are not the same in X11 as in SVG, which is what Qt uses.
    static const struct { const char *name; QRgb rgb; } different[] = {
        {"gray", 0xffbebebe}, {"grey", 0xffbebebe}, {"green", 0xff00ff00},
        {"maroon", 0xffb03060}, {"purple", 0xffa020f0},
    };
    for (const auto &color : different)
        if (s == QLatin1String(color.name))
            return QColor(color.rgb);

    static const QRegularExpression grayLevel(QStringLiteral("^gr[ae]y(\\d{1,3})$"));
    const QRegularExpressionMatch match = grayLevel.match(s);
    if (match.hasMatch()) {
        const int level = qRound(qMin(match.captured(1).toInt(), 100) * 2.55);
        return QColor(level, level, level);
    }

    return QColor(s);
}

//
// Loading
//

namespace {

using Area = HexLayout::Area;

int positiveNumber(QXmlStreamReader &xml, int max)
{
    bool ok;
    const QString text = xml.readElementText().trimmed();
    const int n = text.toInt(&ok);
    if (!ok || n < 1 || n > max)
        throw Error(tr("Line %1: '%2' is not a valid number.").arg(xml.lineNumber()).arg(text));
    return n;
}

/// Colours that are missing or not valid leave the present ones as they are.
void readColors(QXmlStreamReader &xml, Area::Colors &colors)
{
    while (xml.readNextStartElement()) {
        const bool foreground = xml.name() == QLatin1String("foreground");
        if (!foreground && xml.name() != QLatin1String("background")) {
            xml.skipCurrentElement();
            continue;
        }
        const QColor color = HexLayout::parseColor(xml.readElementText());
        if (color.isValid())
            (foreground ? colors.foreground : colors.background) = color;
    }
}

void readRow(QXmlStreamReader &xml, Area &area, int row)
{
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("evencolumn"))
            readColors(xml, area.normal[row][0]);
        else if (xml.name() == QLatin1String("oddcolumn"))
            readColors(xml, area.normal[row][1]);
        else if (xml.name() == QLatin1String("selectedcolumn"))
            readColors(xml, area.selection[row]);
        else if (xml.name() == QLatin1String("patternmatchcolumn"))
            readColors(xml, area.patternMatch[row]);
        else
            xml.skipCurrentElement();
    }
}

void readDisplay(QXmlStreamReader &xml, Area &area)
{
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("evenrow"))
            readRow(xml, area, 0);
        else if (xml.name() == QLatin1String("oddrow"))
            readRow(xml, area, 1);
        else if (xml.name() == QLatin1String("font"))
            area.font = HexLayout::parseFont(xml.readElementText());
        else
            xml.skipCurrentElement();
    }
}

/// Returns false if the type of the area is unknown.
bool readArea(QXmlStreamReader &xml, Area &area)
{
    static const struct { const char *name; Area::Type type; } types[] = {
        {"offset", Area::Offset}, {"separator", Area::Separator},
        {"hexadecimal", Area::Hexadecimal}, {"decimal", Area::Decimal},
        {"octal", Area::Octal}, {"binary", Area::Binary}, {"ascii", Area::Ascii},
    };
    const auto name = xml.attributes().value(QLatin1String("type"));
    bool known = false;
    for (const auto &type : types) {
        if (name == QLatin1String(type.name)) {
            area.type = type.type;
            known = true;
        }
    }

    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("bpr"))
            area.fixedBytesPerRow = positiveNumber(xml, 4096);
        else if (xml.name() == QLatin1String("grouping"))
            area.grouping = positiveNumber(xml, 4096);
        else if (xml.name() == QLatin1String("bytes"))
            area.offsetBytes = positiveNumber(xml, 8);
        else if (xml.name() == QLatin1String("case"))
            area.uppercase = xml.readElementText().trimmed() == QLatin1String("upper");
        else if (xml.name() == QLatin1String("display"))
            readDisplay(xml, area);
        else
            xml.skipCurrentElement();
    }
    if (area.type == Area::Ascii)
        area.grouping = 1;
    return known;
}

} // namespace

HexLayout HexLayout::load(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw Error(file.errorString());

    HexLayout layout;
    layout.path = path;
    QXmlStreamReader xml(&file);
    if (xml.readNextStartElement() && xml.name() != QLatin1String("layout"))
        throw Error(tr("The file is not a layout."));
    while (xml.readNextStartElement()) {
        Area area;
        if (xml.name() != QLatin1String("area"))
            xml.skipCurrentElement();
        else if (readArea(xml, area))
            layout.areas.push_back(area);
    }
    if (xml.hasError())
        throw Error(tr("Line %1: %2").arg(xml.lineNumber()).arg(xml.errorString()));
    if (layout.areas.empty())
        throw Error(tr("The layout has no areas."));
    return layout;
}
