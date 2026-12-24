// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "PatternEdit.h"

#include "Error.h"
#include "NumberFormat.h"

#include <QCompleter>
#include <QStringListModel>

HistoryEdit::HistoryEdit(QWidget *parent) : QLineEdit(parent)
{
    setCompleter(new QCompleter(new QStringListModel(this), this));
    completer()->setCaseSensitivity(Qt::CaseInsensitive);
}

void HistoryEdit::rememberText()
{
    auto *model = static_cast<QStringListModel *>(completer()->model());
    QStringList list = model->stringList();
    list.removeAll(text());
    list.prepend(text());
    model->setStringList(list.mid(0, 50));
}

PatternEdit::PatternEdit(QWidget *parent)
    : QObject(parent), m_edit(new HistoryEdit(parent)), m_base(new QComboBox(parent))
{
    m_base->addItem(tr("Hexadecimal"), 16);
    m_base->addItem(tr("Decimal"), 10);
    m_base->addItem(tr("Octal"), 8);
    m_base->addItem(tr("Binary"), 2);
    m_base->addItem(tr("Text"), 0);
    connect(m_edit, &QLineEdit::textChanged, this, &PatternEdit::changed);
    connect(m_base, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PatternEdit::changed);
}

QByteArray PatternEdit::bytes() const
{
    const QString text = m_edit->text();
    const int base = m_base->currentData().toInt();
    if (base == 0)
        return text.toUtf8();
    const QByteArray bytes = NumberFormat::bytesFromString(text, base);
    if (bytes.isEmpty() && !text.isEmpty())
        throw FormatError(tr("Strings representing numbers cannot consist of whitespace characters only."));
    return bytes;
}

void PatternEdit::setBytes(const QByteArray &bytes, int base)
{
    if (base == 0) {
        // Only if the very same bytes would result from the text.
        for (char c : bytes)
            if (c < 32 || c > 126)
                base = 16;
    }
    m_base->setCurrentIndex(m_base->findData(base));
    m_edit->setText(base == 0 ? QString::fromLatin1(bytes) : NumberFormat::bytesToString(bytes, base));
}
