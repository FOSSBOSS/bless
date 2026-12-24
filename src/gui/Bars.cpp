// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Bars.h"

#include "Error.h"
#include "NumberFormat.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QStyle>

static const int Margin = 4;

void Bar::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
        emit closeRequested();
    else
        QWidget::keyPressEvent(event);
}

QToolButton *Bar::createCloseButton()
{
    auto *button = new QToolButton(this);
    button->setAutoRaise(true);
    button->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    button->setToolTip(tr("Close"));
    connect(button, &QToolButton::clicked, this, &Bar::closeRequested);
    return button;
}

static void focus(QLineEdit *edit)
{
    edit->setFocus();
    edit->selectAll();
}

//
// FindReplaceBar
//

FindReplaceBar::FindReplaceBar(QWidget *parent)
    : Bar(parent), m_search(new PatternEdit(this)), m_replace(new PatternEdit(this))
{
    auto *findNext = new QPushButton(tr("Find Next"), this);
    auto *findPrevious = new QPushButton(tr("Find Previous"), this);
    auto *replace = new QPushButton(tr("Replace"), this);
    auto *replaceAll = new QPushButton(tr("Replace All"), this);
    auto *searchLabel = new QLabel(tr("Search for:"), this);
    auto *replaceLabel = new QLabel(tr("Replace with:"), this);
    auto *replaceAs = new QLabel(tr("as"), this);
    searchLabel->setBuddy(m_search->edit());
    replaceLabel->setBuddy(m_replace->edit());
    m_search->edit()->setObjectName(QStringLiteral("searchPattern"));
    m_replace->edit()->setObjectName(QStringLiteral("replacePattern"));

    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(Margin, Margin, Margin, Margin);
    grid->addWidget(searchLabel, 0, 0);
    grid->addWidget(m_search->edit(), 0, 1);
    grid->addWidget(new QLabel(tr("as"), this), 0, 2);
    grid->addWidget(m_search->baseCombo(), 0, 3);
    grid->addWidget(findNext, 0, 4);
    grid->addWidget(findPrevious, 0, 5);
    grid->addWidget(createCloseButton(), 0, 6);
    grid->addWidget(replaceLabel, 1, 0);
    grid->addWidget(m_replace->edit(), 1, 1);
    grid->addWidget(replaceAs, 1, 2);
    grid->addWidget(m_replace->baseCombo(), 1, 3);
    grid->addWidget(replace, 1, 4);
    grid->addWidget(replaceAll, 1, 5);
    grid->setColumnStretch(1, 1);
    m_replaceWidgets = {replaceLabel, m_replace->edit(), replaceAs, m_replace->baseCombo(), replace, replaceAll};

    connect(findNext, &QPushButton::clicked, this, &FindReplaceBar::findNextRequested);
    connect(findPrevious, &QPushButton::clicked, this, &FindReplaceBar::findPreviousRequested);
    connect(replace, &QPushButton::clicked, this, &FindReplaceBar::replaceRequested);
    connect(replaceAll, &QPushButton::clicked, this, &FindReplaceBar::replaceAllRequested);
    connect(m_search->edit(), &QLineEdit::returnPressed, findNext, &QPushButton::click);
    connect(m_replace->edit(), &QLineEdit::returnPressed, replace, &QPushButton::click);

    const auto update = [=] {
        for (QPushButton *button : {findNext, findPrevious, replace, replaceAll})
            button->setEnabled(!m_search->isEmpty());
    };
    connect(m_search, &PatternEdit::changed, this, update);
    update();
}

void FindReplaceBar::open(bool withReplace)
{
    for (QWidget *widget : m_replaceWidgets)
        widget->setVisible(withReplace);
    show();
    focus(withReplace && !m_search->isEmpty() ? m_replace->edit() : m_search->edit());
}

//
// GotoOffsetBar
//

GotoOffsetBar::GotoOffsetBar(QWidget *parent) : Bar(parent), m_edit(new HistoryEdit(this))
{
    auto *label = new QLabel(tr("Offset:"), this);
    label->setBuddy(m_edit);
    auto *button = new QPushButton(tr("Go to Offset"), this);
    button->setEnabled(false);
    m_edit->setObjectName(QStringLiteral("gotoOffset"));

    auto *box = new QHBoxLayout(this);
    box->setContentsMargins(Margin, Margin, Margin, Margin);
    box->addWidget(label);
    box->addWidget(m_edit, 1);
    box->addWidget(button);
    box->addWidget(createCloseButton());

    connect(m_edit, &QLineEdit::textChanged, button, [=](const QString &text) { button->setEnabled(!text.isEmpty()); });
    connect(m_edit, &QLineEdit::returnPressed, button, &QPushButton::click);
    connect(button, &QPushButton::clicked, this, [this] { emit requested(m_edit->text()); });
}

void GotoOffsetBar::open()
{
    show();
    focus(m_edit);
}

//
// SelectRangeBar
//

SelectRangeBar::SelectRangeBar(QWidget *parent)
    : Bar(parent), m_from(new HistoryEdit(this)), m_to(new HistoryEdit(this))
{
    auto *button = new QPushButton(tr("Select"), this);
    button->setEnabled(false);
    m_from->setObjectName(QStringLiteral("selectFrom"));
    m_to->setObjectName(QStringLiteral("selectTo"));

    auto *box = new QHBoxLayout(this);
    box->setContentsMargins(Margin, Margin, Margin, Margin);
    box->addWidget(new QLabel(tr("Select range from:"), this));
    box->addWidget(m_from, 1);
    box->addWidget(new QLabel(tr("to/±length"), this));
    box->addWidget(m_to, 1);
    box->addWidget(button);
    box->addWidget(createCloseButton());

    for (QLineEdit *edit : {m_from, m_to}) {
        connect(edit, &QLineEdit::textChanged, button,
                [=] { button->setEnabled(!m_from->text().isEmpty() && !m_to->text().isEmpty()); });
        connect(edit, &QLineEdit::returnPressed, button, &QPushButton::click);
    }
    connect(button, &QPushButton::clicked, this, &SelectRangeBar::requested);
}

void SelectRangeBar::open(const Range &selection, qint64 cursor)
{
    m_from->setText(QString::number(selection.isEmpty() ? cursor : selection.start));
    if (!selection.isEmpty())
        m_to->setText(QString::number(selection.end));
    show();
    focus(m_from);
}

std::pair<qint64, qint64> SelectRangeBar::parse(const QString &from, const QString &to, QString *errorTitle)
{
    *errorTitle = tr("Error in From Offset Format");
    const qint64 start = NumberFormat::parse(from);

    *errorTitle = tr("Error in To Offset Format");
    QString text = to.trimmed();
    const int sign = text.startsWith(QLatin1Char('+')) ? 1 : text.startsWith(QLatin1Char('-')) ? -1 : 0;
    if (sign == 0)
        return {start, NumberFormat::parse(text)};

    const qint64 length = NumberFormat::parse(text.mid(1));
    if (length == 0)
        throw FormatError(tr("The length must be at least 1."));
    if (sign > 0 && start > std::numeric_limits<qint64>::max() - length)
        throw FormatError(tr("The length is too large."));
    return {start, start + sign * (length - 1)};
}

//
// BitwiseBar
//

BitwiseBar::BitwiseBar(QWidget *parent)
    : Bar(parent), m_source(new QLabel(this)), m_operation(new QComboBox(this)), m_operand(new PatternEdit(this))
{
    m_operation->addItems({tr("AND"), tr("OR"), tr("XOR"), tr("NOT")});
    auto *button = new QPushButton(tr("Execute"), this);
    auto *asLabel = new QLabel(tr("as"), this);
    m_source->setToolTip(tr("Click to change the number base"));
    m_source->installEventFilter(this);
    m_operand->edit()->setObjectName(QStringLiteral("operand"));
    m_operation->setObjectName(QStringLiteral("operation"));

    auto *box = new QHBoxLayout(this);
    box->setContentsMargins(Margin, Margin, Margin, Margin);
    box->addWidget(m_source);
    box->addWidget(m_operation);
    box->addWidget(m_operand->edit(), 1);
    box->addWidget(asLabel);
    box->addWidget(m_operand->baseCombo());
    box->addWidget(button);
    box->addWidget(createCloseButton());

    const auto update = [=] {
        const bool hasOperand = operation() != Not;
        m_operand->edit()->setEnabled(hasOperand);
        m_operand->baseCombo()->setEnabled(hasOperand);
        button->setEnabled(isReady());
        emit readyChanged();
    };
    connect(m_operation, QOverload<int>::of(&QComboBox::currentIndexChanged), this, update);
    connect(m_operand, &PatternEdit::changed, this, update);
    connect(m_operand->edit(), &QLineEdit::returnPressed, button, &QPushButton::click);
    connect(button, &QPushButton::clicked, this, &BitwiseBar::requested);
    update();
}

void BitwiseBar::setSource(const Range &selection, qint64 cursor)
{
    m_sourceRange = selection.isEmpty() ? Range(cursor, cursor) : selection;
    updateSource();
}

void BitwiseBar::updateSource()
{
    m_source->setText(QStringLiteral("(%1,%2)")
                          .arg(NumberFormat::toString(m_sourceRange.start, m_base, true, true, 1),
                               NumberFormat::toString(m_sourceRange.end, m_base, true, true, 1)));
}

bool BitwiseBar::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_source && event->type() == QEvent::MouseButtonPress) {
        m_base = m_base == 8 ? 10 : m_base == 10 ? 16 : 8;
        updateSource();
        return true;
    }
    return Bar::eventFilter(object, event);
}

void BitwiseBar::open()
{
    show();
    if (operation() == Not)
        m_operation->setFocus();
    else
        focus(m_operand->edit());
}
