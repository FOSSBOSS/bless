// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QWidget>

class AsyncOperation;

/// Shows the progress of an operation, with a button to cancel it. It only
/// appears if the operation takes a while, and disappears with it.
class ProgressRow : public QWidget
{
    Q_OBJECT
public:
    ProgressRow(AsyncOperation *operation, QWidget *parent);
};
