// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "LayoutDialog.h"

#include "Config.h"
#include "Error.h"
#include "HexView.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

LayoutDialog::LayoutDialog(const QString &currentPath, QWidget *parent)
    : QDialog(parent),
      m_list(new QTreeWidget(this)),
      m_buffer(new ByteBuffer(this)),
      m_error(new QLabel(this))
{
    setWindowTitle(tr("Select Layout"));

    QByteArray sample;
    for (int i = 0; i < 256; ++i)
        sample.append(char(i));
    m_buffer->append(sample);
    m_preview = new HexView(m_buffer, this);
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->hide();

    m_list->setHeaderLabel(tr("Available Layouts"));
    m_list->setRootIsDecorated(false);

    auto *right = new QWidget(this);
    auto *rightBox = new QVBoxLayout(right);
    rightBox->setContentsMargins(0, 0, 0, 0);
    rightBox->addWidget(new QLabel(tr("Preview"), right));
    rightBox->addWidget(m_preview, 1);
    rightBox->addWidget(m_error);

    auto *splitter = new QSplitter(this);
    splitter->addWidget(m_list);
    splitter->addWidget(right);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({260, 640});
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setEnabled(false);
    auto *box = new QVBoxLayout(this);
    box->addWidget(splitter, 1);
    box->addWidget(buttons);
    resize(900, 420);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_list, &QTreeWidget::currentItemChanged, this, &LayoutDialog::showItem);
    connect(m_list, &QTreeWidget::itemActivated, m_ok, &QPushButton::click);

    addLayouts(tr("System-wide Layouts"), HexLayout::builtInDir(), currentPath);
    addLayouts(tr("User Layouts"), Config::userPath(QStringLiteral("layouts")), currentPath);
    m_list->expandAll();
}

LayoutDialog::~LayoutDialog()
{
    delete m_preview; // before its buffer
}

void LayoutDialog::addLayouts(const QString &title, const QString &dir, const QString &currentPath)
{
    auto *header = new QTreeWidgetItem(m_list, {title});
    header->setFlags(Qt::ItemIsEnabled);
    const QString current = HexLayout::findFile(currentPath);
    const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.layout")}, QDir::Files, QDir::Name);
    for (const QFileInfo &file : files) {
        auto *item = new QTreeWidgetItem(header, {file.completeBaseName()});
        item->setToolTip(0, file.filePath());
        item->setData(0, Qt::UserRole, file.filePath());
        // The same layout may have been loaded from the files of the original program.
        if (!m_list->currentItem()
            && (file.filePath() == current || (dir == HexLayout::builtInDir()
                                               && file.fileName() == QFileInfo(current).fileName())))
            m_list->setCurrentItem(item);
    }
}

void LayoutDialog::showItem(QTreeWidgetItem *item)
{
    const QString path = item ? item->data(0, Qt::UserRole).toString() : QString();
    if (path.isEmpty())
        return;
    try {
        m_layout = HexLayout::load(path);
        m_preview->setHexLayout(m_layout);
        m_error->hide();
        m_ok->setEnabled(true);
    } catch (const Error &e) {
        m_error->setText(tr("Error parsing layout file '%1'").arg(path) + QLatin1Char('\n') + e.message());
        m_error->show();
        m_ok->setEnabled(false);
    }
}
