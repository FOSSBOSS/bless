// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "MessageBoxes.h"

#include <QMessageBox>

static void showBox(QMessageBox::Icon icon, QWidget *parent, const QString &summary, const QString &details)
{
    auto *box = new QMessageBox(icon, QStringLiteral("Bless"), summary, QMessageBox::Ok, parent);
    box->setTextFormat(Qt::PlainText);
    box->setInformativeText(details);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void showError(QWidget *parent, const QString &summary, const QString &details)
{
    showBox(QMessageBox::Critical, parent, summary, details);
}

void showInformation(QWidget *parent, const QString &summary, const QString &details)
{
    showBox(QMessageBox::Information, parent, summary, details);
}
