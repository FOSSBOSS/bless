// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QIcon>

namespace Icons {

enum Id { New, Open, Save, Undo, Redo, Cut, Copy, Paste, Find, Replace };

/// An icon from the theme of the desktop or, if it has none, a simple
/// drawing in the colour of the text.
QIcon get(Id id);

} // namespace Icons
