// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "ConversionTable.h"

#include "ByteBuffer.h"
#include "NumberFormat.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QStyle>
#include <QToolButton>
#include <cmath>
#include <cstring>

ConversionTable::ConversionTable(QWidget *parent) : QWidget(parent)
{
    static const struct { const char *label; const char *name; int row; int column; } layout[FieldCount] = {
        {QT_TR_NOOP("Signed 8 bit:"), "signed8", 0, 0},
        {QT_TR_NOOP("Unsigned 8 bit:"), "unsigned8", 1, 0},
        {QT_TR_NOOP("Signed 16 bit:"), "signed16", 2, 0},
        {QT_TR_NOOP("Unsigned 16 bit:"), "unsigned16", 3, 0},
        {QT_TR_NOOP("Signed 32 bit:"), "signed32", 4, 0},
        {QT_TR_NOOP("Unsigned 32 bit:"), "unsigned32", 5, 0},
        {QT_TR_NOOP("Signed 64 bit:"), "signed64", 0, 1},
        {QT_TR_NOOP("Unsigned 64 bit:"), "unsigned64", 1, 1},
        {QT_TR_NOOP("Float 32 bit:"), "float32", 2, 1},
        {QT_TR_NOOP("Float 64 bit:"), "float64", 3, 1},
        {QT_TR_NOOP("Hexadecimal:"), "hexadecimal", 0, 2},
        {QT_TR_NOOP("Decimal:"), "decimal", 1, 2},
        {QT_TR_NOOP("Octal:"), "octal", 2, 2},
        {QT_TR_NOOP("Binary:"), "binary", 3, 2},
        {QT_TR_NOOP("ASCII Text:"), "ascii", 4, 2},
    };

    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(6, 4, 6, 4);
    grid->setVerticalSpacing(3);
    for (int i = 0; i < FieldCount; ++i) {
        auto *edit = new QLineEdit(this);
        edit->setReadOnly(true);
        edit->setObjectName(QLatin1String(layout[i].name));
        m_fields[i] = edit;
        auto *label = new QLabel(tr(layout[i].label), this);
        label->setBuddy(edit);
        // Leave some space between the columns.
        grid->addWidget(label, layout[i].row, layout[i].column * 3);
        grid->addWidget(edit, layout[i].row, layout[i].column * 3 + 1);
    }
    for (int column = 0; column < 3; ++column)
        grid->setColumnStretch(column * 3 + 1, column == 0 ? 2 : column == 1 ? 4 : 5);
    grid->setColumnMinimumWidth(2, 6);
    grid->setColumnMinimumWidth(5, 6);

    m_littleEndian = new QCheckBox(tr("Show little endian decoding"), this);
    m_unsignedAsHex = new QCheckBox(tr("Show unsigned as hexadecimal"), this);
    grid->addWidget(m_littleEndian, 6, 0, 1, 2);
    grid->addWidget(m_unsignedAsHex, 6, 3, 1, 2);
    connect(m_littleEndian, &QCheckBox::toggled, this, &ConversionTable::update);
    connect(m_unsignedAsHex, &QCheckBox::toggled, this, &ConversionTable::update);

    auto *close = new QToolButton(this);
    close->setAutoRaise(true);
    close->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    close->setToolTip(tr("Close"));
    connect(close, &QToolButton::clicked, this, &ConversionTable::closeRequested);
    grid->addWidget(close, 0, 8, Qt::AlignTop);

    update();
}

void ConversionTable::showBytes(const ByteBuffer *buffer, qint64 offset)
{
    m_bytes = buffer ? buffer->read(offset, 8) : QByteArray();
    update();
}

/// As .NET, and so the original, writes them.
static QString formatFloat(double value, int precision)
{
    if (std::isnan(value))
        return QStringLiteral("NaN");
    if (std::isinf(value))
        return value > 0 ? QStringLiteral("Infinity") : QStringLiteral("-Infinity");
    return QString::number(value, 'g', precision).replace(QLatin1Char('e'), QLatin1Char('E'));
}

void ConversionTable::update()
{
    const auto show = [this](Field field, bool available, const QString &text) {
        const QString s = available ? text : QStringLiteral("---");
        if (m_fields[field]->text() != s) {
            m_fields[field]->setText(s);
            m_fields[field]->setCursorPosition(0);
        }
    };

    const auto integer = [this](int size) {
        quint64 value = 0;
        for (int i = 0; i < size && size <= m_bytes.size(); ++i)
            value = value << 8 | quint8(m_bytes[m_littleEndian->isChecked() ? size - 1 - i : i]);
        return value;
    };
    static const struct { int size; Field signedField; Field unsignedField; } integers[] = {
        {1, Signed8, Unsigned8}, {2, Signed16, Unsigned16},
        {4, Signed32, Unsigned32}, {8, Signed64, Unsigned64},
    };
    for (const auto &type : integers) {
        const bool available = m_bytes.size() >= type.size;
        const quint64 value = integer(type.size);
        const int unused = 64 - 8 * type.size;
        show(type.signedField, available, QString::number(qint64(value << unused) >> unused));
        show(type.unsignedField, available,
             m_unsignedAsHex->isChecked() ? QStringLiteral("0x") + QString::number(value, 16)
                                          : QString::number(value));
    }

    float f;
    double d;
    const quint32 bits32 = quint32(integer(4));
    const quint64 bits64 = integer(8);
    std::memcpy(&f, &bits32, sizeof f);
    std::memcpy(&d, &bits64, sizeof d);
    show(Float32, m_bytes.size() >= 4, formatFloat(double(f), 7));
    show(Float64, m_bytes.size() >= 8, formatFloat(d, 15));

    const QByteArray first = m_bytes.left(4);
    QString ascii;
    for (char c : first)
        ascii += QLatin1Char(c >= 32 && c < 127 ? c : '.');
    show(Hexadecimal, !first.isEmpty(), NumberFormat::bytesToString(first, 16));
    show(Decimal, !first.isEmpty(), NumberFormat::bytesToString(first, 10));
    show(Octal, !first.isEmpty(), NumberFormat::bytesToString(first, 8));
    show(Binary, !first.isEmpty(), NumberFormat::bytesToString(first, 2));
    show(Ascii, !first.isEmpty(), ascii);
}
