// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "ExportDialog.h"

#include "Config.h"
#include "DocumentView.h"
#include "Error.h"
#include "MessageBoxes.h"
#include "NumberFormat.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QTimer>

static QString patternsPath()
{
    return Config::userPath(QStringLiteral("export_patterns"));
}

ExportDialog::ExportDialog(std::function<DocumentView *()> currentDocument, QWidget *parent)
    : QDialog(parent), m_currentDocument(std::move(currentDocument))
{
    setWindowTitle(tr("Export Bytes"));

    m_type = new QComboBox(this);
    m_type->addItem(tr("Export as Text"), Exporter::Text);
    m_type->addItem(tr("Export as HTML"), Exporter::Html);
    m_file = new QLineEdit(this);
    m_file->setObjectName(QStringLiteral("exportFile"));
    auto *select = new QPushButton(tr("Select..."), this);
    m_pattern = new QComboBox(this);
    m_pattern->setObjectName(QStringLiteral("exportPattern"));
    m_pattern->setEditable(true);
    m_pattern->setInsertPolicy(QComboBox::NoInsert);
    m_pattern->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_pattern->setMinimumContentsLength(40);
    m_pattern->setToolTip(tr("For example %E\"8\"p\"0x\"x\", \"%\\n writes rows of 8 hexadecimal numbers.\n"
                             "All the commands are described in Help → Contents."));
    auto *save = new QPushButton(tr("Save"), this);
    save->setToolTip(tr("Add the pattern to the list"));
    auto *remove = new QPushButton(tr("Delete"), this);
    remove->setToolTip(tr("Remove the pattern from the list"));

    auto *typeLabel = new QLabel(tr("Export &type:"), this);
    typeLabel->setBuddy(m_type);
    auto *fileLabel = new QLabel(tr("Export to &file:"), this);
    fileLabel->setBuddy(m_file);
    auto *patternLabel = new QLabel(tr("Export &pattern:"), this);
    patternLabel->setBuddy(m_pattern);

    auto *range = new QGroupBox(tr("Range"), this);
    m_wholeFile = new QRadioButton(tr("&Whole file"), range);
    m_selection = new QRadioButton(tr("Current &selection"), range);
    m_range = new QRadioButton(tr("F&rom"), range);
    m_from = new QLineEdit(range);
    m_to = new QLineEdit(range);
    m_from->setEnabled(false);
    m_to->setEnabled(false);
    m_wholeFile->setChecked(true);
    connect(m_range, &QRadioButton::toggled, m_from, &QWidget::setEnabled);
    connect(m_range, &QRadioButton::toggled, m_to, &QWidget::setEnabled);
    auto *rangeRow = new QHBoxLayout;
    rangeRow->addWidget(m_range);
    rangeRow->addWidget(m_from);
    rangeRow->addWidget(new QLabel(tr("to"), range));
    rangeRow->addWidget(m_to);
    auto *rangeBox = new QVBoxLayout(range);
    rangeBox->addWidget(m_wholeFile);
    rangeBox->addWidget(m_selection);
    rangeBox->addLayout(rangeRow);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 1000);
    m_cancel = new QPushButton(tr("Cancel"), this);
    auto *progressRow = new QHBoxLayout;
    progressRow->addWidget(m_progress, 1);
    progressRow->addWidget(m_cancel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_close = buttons->button(QDialogButtonBox::Close);
    m_export = buttons->addButton(tr("Export"), QDialogButtonBox::ActionRole);
    m_export->setDefault(true);

    auto *grid = new QGridLayout(this);
    grid->addWidget(typeLabel, 0, 0);
    grid->addWidget(m_type, 0, 1);
    grid->addWidget(fileLabel, 1, 0);
    grid->addWidget(m_file, 1, 1);
    grid->addWidget(select, 1, 2, 1, 2);
    grid->addWidget(patternLabel, 2, 0);
    grid->addWidget(m_pattern, 2, 1);
    grid->addWidget(save, 2, 2);
    grid->addWidget(remove, 2, 3);
    grid->addWidget(range, 3, 0, 1, 4);
    grid->addLayout(progressRow, 4, 0, 1, 4);
    grid->addWidget(buttons, 5, 0, 1, 4);
    grid->setColumnStretch(1, 1);

    QFile file(patternsPath());
    if (file.open(QIODevice::ReadOnly)) {
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
        for (const QString &line : lines)
            if (!line.trimmed().isEmpty())
                m_pattern->addItem(line);
    }

    m_timer = new QTimer(this);
    m_timer->setInterval(100);
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (m_operation)
            m_progress->setValue(int(m_operation->progress() * 1000));
    });
    connect(select, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Select file"), m_file->text(), QString(),
                                                          nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty())
            m_file->setText(path);
    });
    connect(save, &QPushButton::clicked, this, &ExportDialog::savePattern);
    connect(remove, &QPushButton::clicked, this, &ExportDialog::deletePattern);
    connect(m_export, &QPushButton::clicked, this, &ExportDialog::startExport);
    connect(buttons, &QDialogButtonBox::rejected, this, &ExportDialog::reject);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        if (m_operation)
            m_operation->cancel();
    });
    connect(m_file, &QLineEdit::textChanged, this, &ExportDialog::updateButtons);
    connect(m_pattern, &QComboBox::editTextChanged, this, &ExportDialog::updateButtons);
    updateButtons();
}

ExportDialog::~ExportDialog()
{
    if (m_operation) {
        disconnect(m_operation, nullptr, this, nullptr);
        delete m_operation; // cancels it
    }
}

void ExportDialog::updateButtons()
{
    const bool running = isRunning();
    m_progress->setVisible(running);
    m_cancel->setVisible(running);
    m_close->setEnabled(!running);
    m_export->setEnabled(!running && !m_file->text().isEmpty() && !m_pattern->currentText().isEmpty());
}

void ExportDialog::reject()
{
    if (!isRunning())
        QDialog::reject();
}

void ExportDialog::savePattern()
{
    const QString pattern = m_pattern->currentText();
    if (!pattern.isEmpty() && m_pattern->findText(pattern, Qt::MatchExactly | Qt::MatchCaseSensitive) < 0) {
        m_pattern->addItem(pattern);
        writePatterns();
    }
}

void ExportDialog::deletePattern()
{
    const int index = m_pattern->findText(m_pattern->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive);
    if (index >= 0) {
        m_pattern->removeItem(index);
        writePatterns();
    }
}

void ExportDialog::writePatterns()
{
    QDir().mkpath(Config::userDir());
    QSaveFile file(patternsPath());
    QByteArray text;
    for (int i = 0; i < m_pattern->count(); ++i)
        text += m_pattern->itemText(i).toUtf8() + '\n';
    if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.commit())
        showError(this, tr("Error saving to file"), file.errorString());
}

void ExportDialog::startExport()
{
    DocumentView *document = m_currentDocument();
    if (!document || isRunning())
        return;
    const Range all = Range::ofLength(0, document->buffer()->size());

    Range range = all;
    if (m_selection->isChecked()) {
        range = document->hexView()->selection();
    } else if (m_range->isChecked()) {
        try {
            range = Range(NumberFormat::parse(m_from->text()), NumberFormat::parse(m_to->text()));
        } catch (const FormatError &e) {
            showError(this, tr("Error in custom range"), e.message());
            return;
        }
    }
    if (range.isEmpty() || range.intersected(all) != range) {
        showError(this, tr("Error in range"),
                  m_selection->isChecked() ? tr("Nothing is selected.")
                      : all.isEmpty()      ? tr("The file is empty.")
                                           : tr("Range is out of file's limits"));
        return;
    }

    const QString path = QFileInfo(m_file->text()).absoluteFilePath();
    if (QFile::exists(path)
        && QMessageBox::question(this, QString(), tr("A file named '%1' already exists.\n\nDo you want to replace it?")
                                     .arg(path), QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            != QMessageBox::Yes)
        return;

    m_operation = new ExportOperation(document->buffer(), range, m_pattern->currentText(),
                                      Exporter::Format(m_type->currentData().toInt()), path);
    connect(m_operation, &AsyncOperation::finished, this, &ExportDialog::exportFinished);
    m_operation->start();
    m_timer->start();
    m_progress->setValue(0);
    updateButtons();
}

void ExportDialog::exportFinished()
{
    const ExportOperation *operation = m_operation;
    m_operation = nullptr; // it deletes itself
    m_timer->stop();
    updateButtons();

    if (operation->result() == AsyncOperation::Result::Finished) {
        emit exported(operation->path());
        accept();
    } else if (operation->result() == AsyncOperation::Result::Failed) {
        showError(this, operation->isPatternError() ? tr("Export Pattern Error") : tr("Exporting Error"),
                  operation->errorString());
    }
}
