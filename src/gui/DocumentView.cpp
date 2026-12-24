// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "DocumentView.h"

#include "Error.h"
#include "MessageBoxes.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

DocumentView::DocumentView(std::unique_ptr<ByteBuffer> buffer, QWidget *parent)
    : QWidget(parent),
      m_buffer(std::move(buffer)),
      m_view(new HexView(m_buffer.get(), this)),
      m_diskBar(new QWidget(this))
{
    auto *label = new QLabel(tr("This file has been changed on disk. You may choose to ignore the "
                                "changes but reloading is the only safe option."), m_diskBar);
    label->setWordWrap(true);
    auto *ignore = new QPushButton(tr("Ignore"), m_diskBar);
    auto *reload = new QPushButton(tr("Reload"), m_diskBar);
    auto *barLayout = new QHBoxLayout(m_diskBar);
    barLayout->setContentsMargins(6, 6, 6, 6);
    barLayout->addWidget(label, 1);
    barLayout->addWidget(ignore);
    barLayout->addWidget(reload);
    m_diskBar->setObjectName(QStringLiteral("diskBar"));
    m_diskBar->hide();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_diskBar);
    layout->addWidget(m_view, 1);
    setFocusProxy(m_view);

    connect(m_buffer.get(), &ByteBuffer::availabilityChanged, m_diskBar,
            [this] { m_diskBar->setVisible(m_buffer->hasDiskConflict()); });
    connect(ignore, &QPushButton::clicked, this, &DocumentView::ignoreDiskChanges);
    connect(reload, &QPushButton::clicked, this, &DocumentView::reload);
}

DocumentView::~DocumentView()
{
    // The view uses the buffer, so it has to go first.
    delete m_view;
}

QString DocumentView::name() const
{
    return m_buffer->hasFile() ? QFileInfo(m_buffer->fileName()).fileName() : m_buffer->fileName();
}

bool DocumentView::isPristine() const
{
    return !m_buffer->hasFile() && !m_buffer->hasChanged() && !m_buffer->canRedo();
}

void DocumentView::ignoreDiskChanges()
{
    QMessageBox box(QMessageBox::Warning, QString(), tr("Are you sure you want to ignore the changes?"),
                    QMessageBox::Cancel, this);
    box.setInformativeText(tr("The parts of the file that you have not edited are read from the disk "
                              "when they are needed, so ignoring these changes may corrupt your data."));
    QPushButton *ignore = box.addButton(tr("Ignore"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == ignore)
        m_buffer->ignoreDiskConflict();
}

void DocumentView::reload()
{
    try {
        m_buffer->revert();
        m_view->setCursor(0);
        m_view->showOffset(0);
    } catch (const Error &e) {
        showError(this, tr("Error reverting file"), tr("The file '%1' cannot be opened: %2")
                  .arg(m_buffer->fileName(), e.message()));
    }
}
