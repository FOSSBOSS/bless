// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QWidget>

class ByteBuffer;
class QCheckBox;
class QLineEdit;

/// Shows the bytes at the cursor converted to several types of numbers.
class ConversionTable : public QWidget
{
    Q_OBJECT
public:
    explicit ConversionTable(QWidget *parent = nullptr);

    QCheckBox *littleEndianCheck() const { return m_littleEndian; }
    QCheckBox *unsignedAsHexCheck() const { return m_unsignedAsHex; }

    /// Show the bytes at an offset; the buffer may be null.
    void showBytes(const ByteBuffer *buffer, qint64 offset);

signals:
    void closeRequested();

private:
    enum Field {
        Signed8, Unsigned8, Signed16, Unsigned16, Signed32, Unsigned32,
        Signed64, Unsigned64, Float32, Float64,
        Hexadecimal, Decimal, Octal, Binary, Ascii, FieldCount
    };

    void update();

    QLineEdit *m_fields[FieldCount];
    QCheckBox *m_littleEndian;
    QCheckBox *m_unsignedAsHex;
    QByteArray m_bytes;
};
