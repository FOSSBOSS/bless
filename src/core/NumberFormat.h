// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QByteArray>
#include <QString>

/// Conversions between numbers or byte sequences and their text representation.
namespace NumberFormat {

/// Digits needed to write any byte in the given base (2, 8, 10 or 16).
int digitsPerByte(int base);

/// Write a non-negative number. With minDigits == 0 the number is padded to
/// digitsPerByte(base). The prefix is "0x" for hexadecimal and "0" for octal.
QString toString(qint64 number, int base, bool prefix = false, bool lowercase = false,
                 int minDigits = 0);

/// Parse a number in an explicit base. Throws FormatError.
qint64 toNumber(const QString &text, int base);

/// Parse a number, taking the base from its form: 0x1f, 017 or 15. Throws FormatError.
qint64 parse(const QString &text);

/// Parse bytes such as "03 ff1a" (whitespace is optional between full-width
/// bytes and required after shorter ones). Throws FormatError.
QByteArray bytesFromString(const QString &text, int base);

/// Write bytes separated by single spaces, e.g. "03 FF 1A".
QString bytesToString(const QByteArray &bytes, int base);

} // namespace NumberFormat
