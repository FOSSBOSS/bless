// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "Exporter.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QTimer;
class DocumentView;

/// Exports bytes as text or HTML according to a pattern.
class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    /// The function returns the document to export, which may change while
    /// the dialog is open, or nullptr.
    ExportDialog(std::function<DocumentView *()> currentDocument, QWidget *parent = nullptr);
    ~ExportDialog() override;

    bool isRunning() const { return m_operation != nullptr; }

signals:
    void exported(const QString &path);

public slots:
    void reject() override;

private:
    void startExport();
    void exportFinished();
    void updateButtons();
    void savePattern();
    void deletePattern();
    void writePatterns();

    const std::function<DocumentView *()> m_currentDocument;
    ExportOperation *m_operation = nullptr;

    QComboBox *m_type;
    QComboBox *m_pattern;
    QLineEdit *m_file;
    QRadioButton *m_wholeFile;
    QRadioButton *m_selection;
    QRadioButton *m_range;
    QLineEdit *m_from;
    QLineEdit *m_to;
    QProgressBar *m_progress;
    QPushButton *m_cancel;
    QPushButton *m_export;
    QPushButton *m_close;
    QTimer *m_timer;
};
