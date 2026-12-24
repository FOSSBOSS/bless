// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "PatternEdit.h"
#include "Range.h"

#include <QToolButton>
#include <QWidget>

class QGridLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;

/// A bar with the options of some tool, shown below the bytes.
class Bar : public QWidget
{
    Q_OBJECT
public:
    explicit Bar(QWidget *parent) : QWidget(parent) {}

signals:
    void closeRequested();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    QToolButton *createCloseButton();
};

class FindReplaceBar : public Bar
{
    Q_OBJECT
public:
    explicit FindReplaceBar(QWidget *parent);

    PatternEdit *searchPattern() const { return m_search; }
    PatternEdit *replacement() const { return m_replace; }
    /// Show the bar either only for finding or also for replacing.
    void open(bool withReplace);

signals:
    void findNextRequested();
    void findPreviousRequested();
    void replaceRequested();
    void replaceAllRequested();

private:
    PatternEdit *m_search;
    PatternEdit *m_replace;
    QList<QWidget *> m_replaceWidgets;
};

class GotoOffsetBar : public Bar
{
    Q_OBJECT
public:
    explicit GotoOffsetBar(QWidget *parent);
    HistoryEdit *edit() const { return m_edit; }
    void open();

signals:
    void requested(const QString &offset);

private:
    HistoryEdit *m_edit;
};

class SelectRangeBar : public Bar
{
    Q_OBJECT
public:
    explicit SelectRangeBar(QWidget *parent);
    HistoryEdit *fromEdit() const { return m_from; }
    HistoryEdit *toEdit() const { return m_to; }
    void open(const Range &selection, qint64 cursor);

    /// Work out the range from what the user has entered, where a sign makes
    /// the end a length. The result may have negative offsets. Throws
    /// FormatError, after setting errorTitle.
    static std::pair<qint64, qint64> parse(const QString &from, const QString &to, QString *errorTitle);

signals:
    void requested();

private:
    HistoryEdit *m_from;
    HistoryEdit *m_to;
};

class BitwiseBar : public Bar
{
    Q_OBJECT
public:
    enum Operation { And, Or, Xor, Not };

    explicit BitwiseBar(QWidget *parent);

    Operation operation() const { return Operation(m_operation->currentIndex()); }
    PatternEdit *operand() const { return m_operand; }
    /// Whether there is all that is needed to do the operation.
    bool isReady() const { return operation() == Not || !m_operand->isEmpty(); }
    /// Show what the operation applies to.
    void setSource(const Range &selection, qint64 cursor);
    void open();

signals:
    void requested();
    void readyChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void updateSource();

    QLabel *m_source;
    QComboBox *m_operation;
    PatternEdit *m_operand;
    Range m_sourceRange;
    int m_base = 16;
};
