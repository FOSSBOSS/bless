// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "ProgressRow.h"

#include "AsyncOperation.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>

ProgressRow::ProgressRow(AsyncOperation *operation, QWidget *parent) : QWidget(parent)
{
    auto *label = new QLabel(operation->description(), this);
    label->setTextFormat(Qt::PlainText);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *bar = new QProgressBar(this);
    bar->setRange(0, 1000);
    auto *cancel = new QPushButton(tr("Cancel"), this);
    auto *box = new QHBoxLayout(this);
    box->setContentsMargins(6, 3, 6, 3);
    box->addWidget(label, 1);
    box->addWidget(bar, 1);
    box->addWidget(cancel);
    hide();

    auto *timer = new QTimer(this);
    timer->start(50);
    connect(timer, &QTimer::timeout, operation, [=] { bar->setValue(int(operation->progress() * 1000)); });
    QTimer::singleShot(500, this, &QWidget::show);
    connect(cancel, &QPushButton::clicked, operation, [=] {
        cancel->setEnabled(false);
        operation->cancel();
    });
    connect(operation, &AsyncOperation::finished, this, [this] {
        hide();
        deleteLater();
    });
}
