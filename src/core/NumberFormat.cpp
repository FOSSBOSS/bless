// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "NumberFormat.h"

#include "Error.h"

#include <QCoreApplication>
#include <limits>

namespace NumberFormat {

static QString tr(const char *text)
{
    return QCoreApplication::translate("NumberFormat", text);
}

int digitsPerByte(int base)
{
    switch (base) {
    case 2: return 8;
    case 16: return 2;
    default: return 3; // octal and decimal
    }
}

QString toString(qint64 number, int base, bool prefix, bool lowercase, int minDigits)
{
    if (base < 2 || base > 16)
        return QString();

    QString s = number > 0 ? QString::number(number, base) : QString();
    if (!lowercase)
        s = s.toUpper();
    s = s.rightJustified(minDigits > 0 ? minDigits : digitsPerByte(base), QLatin1Char('0'));

    if (prefix && base == 16)
        s.prepend(QLatin1String("0x"));
    else if (prefix && base == 8 && !s.startsWith(QLatin1Char('0')))
        s.prepend(QLatin1Char('0'));
    return s;
}

static int digitValue(QChar c, int base)
{
    const ushort u = c.unicode();
    int v = -1;
    if (u >= '0' && u <= '9')
        v = u - '0';
    else if (u >= 'a' && u <= 'f')
        v = u - 'a' + 10;
    else if (u >= 'A' && u <= 'F')
        v = u - 'A' + 10;

    if (v < 0 || v >= base)
        throw FormatError(
            tr("Character '%1' is not valid in a number of base %2.").arg(c).arg(base));
    return v;
}

qint64 toNumber(const QString &text, int base)
{
    if (text.isEmpty())
        throw FormatError(tr("The string to parse is empty."));

    qint64 value = 0;
    for (QChar c : text) {
        const int digit = digitValue(c, base);
        if (value > (std::numeric_limits<qint64>::max() - digit) / base)
            throw FormatError(tr("The number '%1' is too large.").arg(text));
        value = value * base + digit;
    }
    return value;
}

qint64 parse(const QString &text)
{
    const QString s = text.trimmed();
    if (s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive))
        return toNumber(s.mid(2), 16);
    if (s.startsWith(QLatin1Char('0')))
        return toNumber(s, 8);
    return toNumber(s, 10);
}

QByteArray bytesFromString(const QString &text, int base)
{
    QByteArray bytes;
    const int maxDigits = digitsPerByte(base);
    int i = 0;
    while (true) {
        while (i < text.size() && text[i].isSpace())
            ++i;
        if (i >= text.size())
            break;

        int n = 1;
        while (n < maxDigits && i + n < text.size() && !text[i + n].isSpace())
            ++n;

        const QString token = text.mid(i, n);
        const qint64 value = toNumber(token, base);
        if (value > 0xff)
            throw FormatError(tr("The number '%1' does not fit in a byte.").arg(token));
        bytes.append(char(value));
        i += n;
    }
    return bytes;
}

QString bytesToString(const QByteArray &bytes, int base)
{
    QString table[256];
    QString s;
    s.reserve(bytes.size() * (digitsPerByte(base) + 1));
    for (char c : bytes) {
        QString &entry = table[quint8(c)];
        if (entry.isEmpty())
            entry = toString(quint8(c), base);
        if (!s.isEmpty())
            s += QLatin1Char(' ');
        s += entry;
    }
    return s;
}

} // namespace NumberFormat
