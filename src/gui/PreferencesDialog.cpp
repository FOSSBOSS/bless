// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "PreferencesDialog.h"

#include "Config.h"
#include "LayoutDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

PreferencesDialog::PreferencesDialog(Preferences *preferences, QWidget *parent)
    : QDialog(parent), m_preferences(preferences)
{
    setWindowTitle(tr("Bless Preferences"));
    auto *tabs = new QTabWidget(this);
    tabs->addTab(createGeneralPage(), tr("General"));
    tabs->addTab(createUndoPage(), tr("Undo"));
    tabs->addTab(createSessionPage(), tr("Session"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
}

QCheckBox *PreferencesDialog::createCheck(const QString &text, const char *key)
{
    const QString name = QLatin1String(key);
    auto *check = new QCheckBox(text, this);
    check->setObjectName(name);
    check->setChecked(m_preferences->isTrue(name));
    connect(check, &QCheckBox::toggled, this, [=](bool on) { m_preferences->set(name, on); });
    return check;
}

QComboBox *PreferencesDialog::createCombo(const char *key, const QList<std::pair<QString, QString>> &choices)
{
    const QString name = QLatin1String(key);
    auto *combo = new QComboBox(this);
    combo->setObjectName(name);
    for (const auto &choice : choices)
        combo->addItem(choice.first, choice.second);
    combo->setCurrentIndex(qMax(0, combo->findData(m_preferences->value(name))));
    connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [=] { m_preferences->set(name, combo->currentData().toString()); });
    return combo;
}

void PreferencesDialog::bindEdit(QLineEdit *edit, const char *key)
{
    const QString name = QLatin1String(key);
    edit->setObjectName(name);
    edit->setText(m_preferences->value(name));
    // Don't save after every key press.
    const auto save = [=] { m_preferences->set(name, edit->text().trimmed()); };
    connect(edit, &QLineEdit::editingFinished, this, save);
    connect(edit, &QLineEdit::textChanged, this, [=] {
        if (!edit->hasFocus())
            save();
    });
    connect(this, &QDialog::finished, this, save);
}

QWidget *PreferencesDialog::createGeneralPage()
{
    auto *page = new QWidget(this);

    auto *layoutGroup = new QGroupBox(tr("Default Layout"), page);
    auto *layoutFile = new QLineEdit(layoutGroup);
    layoutFile->setPlaceholderText(tr("Built-in layout"));
    layoutFile->setClearButtonEnabled(true);
    layoutFile->setMinimumWidth(280);
    bindEdit(layoutFile, "Default.Layout.File");
    auto *selectLayout = new QPushButton(tr("&Select Layout..."), layoutGroup);
    connect(selectLayout, &QPushButton::clicked, this, [=] {
        LayoutDialog dialog(layoutFile->text(), this);
        if (dialog.exec() == QDialog::Accepted)
            layoutFile->setText(dialog.selectedPath());
    });
    auto *layoutLabel = new QLabel(tr("Layout &File:"), layoutGroup);
    layoutLabel->setBuddy(layoutFile);
    auto *layoutGrid = new QGridLayout(layoutGroup);
    layoutGrid->addWidget(layoutLabel, 0, 0);
    layoutGrid->addWidget(layoutFile, 0, 1);
    layoutGrid->addWidget(selectLayout, 0, 2);
    layoutGrid->addWidget(createCheck(tr("Use layout of currently active &tab if any"),
                                      "Default.Layout.UseCurrent"), 1, 0, 1, 3);

    auto *misc = new QGroupBox(tr("Misc"), page);
    auto *tempDir = new QLineEdit(misc);
    tempDir->setPlaceholderText(tr("Same as the file being saved"));
    bindEdit(tempDir, "ByteBuffer.TempDir");
    auto *selectDir = new QPushButton(tr("Select..."), misc);
    connect(selectDir, &QPushButton::clicked, this, [=] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Directory"), tempDir->text());
        if (!dir.isEmpty())
            tempDir->setText(dir);
    });
    auto *tempRow = new QHBoxLayout;
    tempRow->addWidget(tempDir);
    tempRow->addWidget(selectDir);
    auto *form = new QFormLayout(misc);
    form->addRow(tr("Default &edit mode:"),
                 createCombo("Default.EditMode", {{tr("Insert"), QStringLiteral("Insert")},
                                                  {tr("Overwrite"), QStringLiteral("Overwrite")}}));
    form->addRow(tr("Temporary Directory:"), tempRow);
    QList<std::pair<QString, QString>> bases;
    for (const char *base : {"10", "2", "8", "16"}) // the first one is the default
        bases.append({QLatin1String(base), QLatin1String(base)});
    form->addRow(tr("Number base of copied offsets:"), createCombo("CopyOffset.NumberBase", bases));
    form->addRow(createCheck(tr("Highlight other occurrences of the selected bytes"), "Highlight.PatternMatch"));

    auto *box = new QVBoxLayout(page);
    box->addWidget(layoutGroup);
    box->addWidget(misc);
    box->addStretch();
    return page;
}

QWidget *PreferencesDialog::createUndoPage()
{
    auto *page = new QWidget(this);

    auto *limit = new QGroupBox(tr("Undo Limit"), page);
    auto *limited = new QRadioButton(tr("&Limit to"), limit);
    auto *unlimited = new QRadioButton(tr("&Unlimited Undo"), limit);
    auto *actions = new QSpinBox(limit);
    actions->setRange(1, 1000000);
    actions->setSuffix(tr(" actions"));
    actions->setValue(m_preferences->toInt(QStringLiteral("Undo.Actions"), 100));
    const bool isLimited = m_preferences->isTrue(QStringLiteral("Undo.Limited"));
    limited->setChecked(isLimited);
    unlimited->setChecked(!isLimited);
    actions->setEnabled(isLimited);
    connect(limited, &QRadioButton::toggled, this, [=](bool on) {
        actions->setEnabled(on);
        m_preferences->set(QStringLiteral("Undo.Limited"), on);
    });
    connect(actions, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [=](int n) { m_preferences->set(QStringLiteral("Undo.Actions"), QString::number(n)); });
    auto *limitGrid = new QGridLayout(limit);
    limitGrid->addWidget(limited, 0, 0);
    limitGrid->addWidget(actions, 0, 1);
    limitGrid->addWidget(unlimited, 1, 0);
    limitGrid->setColumnStretch(2, 1);

    auto *keep = new QGroupBox(tr("Keep Undo History After Save"), page);
    auto *keepBox = new QVBoxLayout(keep);
    const QString key = QStringLiteral("Undo.KeepAfterSave");
    const std::pair<QString, QString> choices[] = {
        {tr("Always"), QStringLiteral("Always")},
        {tr("What fits in main memory"), QStringLiteral("Memory")},
        {tr("Never"), QStringLiteral("Never")},
    };
    for (const auto &choice : choices) {
        auto *radio = new QRadioButton(choice.first, keep);
        const QString value = choice.second;
        radio->setChecked(m_preferences->value(key) == value);
        connect(radio, &QRadioButton::toggled, this, [=](bool on) {
            if (on)
                m_preferences->set(key, value);
        });
        keepBox->addWidget(radio);
    }

    auto *box = new QVBoxLayout(page);
    box->addWidget(limit);
    box->addWidget(keep);
    box->addStretch();
    return page;
}

QWidget *PreferencesDialog::createSessionPage()
{
    auto *page = new QWidget(this);
    auto *load = createCheck(tr("&Load previous session on startup"), "Session.LoadPrevious");
    auto *details = new QWidget(page);
    details->setEnabled(load->isChecked());
    connect(load, &QCheckBox::toggled, details, &QWidget::setEnabled);

    auto *detailsBox = new QVBoxLayout(details);
    detailsBox->setContentsMargins(20, 0, 0, 0);
    detailsBox->addWidget(createCheck(tr("&Ask before loading session"), "Session.AskBeforeLoading"));
    detailsBox->addWidget(createCheck(tr("Remember cursor &position"), "Session.RememberCursorPosition"));
    detailsBox->addWidget(createCheck(tr("Remember &window geometry"), "Session.RememberWindowGeometry"));

    auto *box = new QVBoxLayout(page);
    box->addWidget(load);
    box->addWidget(details);
    box->addStretch();
    return page;
}
