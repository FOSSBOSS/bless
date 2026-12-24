// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QDialog>

class Preferences;
class QCheckBox;
class QComboBox;
class QLineEdit;

/// Changes to the preferences are applied immediately.
class PreferencesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PreferencesDialog(Preferences *preferences, QWidget *parent = nullptr);

private:
    QWidget *createGeneralPage();
    QWidget *createUndoPage();
    QWidget *createSessionPage();

    QCheckBox *createCheck(const QString &text, const char *key);
    /// A choice between values of a preference, which are given along with their texts.
    QComboBox *createCombo(const char *key, const QList<std::pair<QString, QString>> &choices);
    void bindEdit(QLineEdit *edit, const char *key);

    Preferences *const m_preferences;
};
