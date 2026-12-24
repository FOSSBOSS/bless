// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QString>

class QWidget;

/// Tell the user about something, without waiting for an answer.
void showError(QWidget *parent, const QString &summary, const QString &details);
void showInformation(QWidget *parent, const QString &summary, const QString &details);
