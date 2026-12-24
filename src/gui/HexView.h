// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "ByteBuffer.h"
#include "HexLayout.h"

#include <QAbstractScrollArea>
#include <QBasicTimer>
#include <QRawFont>

/// Displays the contents of a buffer in several areas side by side, and lets
/// the user select and edit bytes.
class HexView : public QAbstractScrollArea
{
    Q_OBJECT
public:
    enum class Show {
        Closest,  ///< scroll as little as possible
        AtTop,
        AtBottom,
        KeepRow,  ///< keep the cursor at the same height in the window
    };

    /// The view doesn't take ownership of the buffer.
    explicit HexView(ByteBuffer *buffer, QWidget *parent = nullptr);

    ByteBuffer *buffer() const { return m_buffer; }

    const HexLayout &hexLayout() const { return m_layout; }
    void setHexLayout(const HexLayout &layout);

    // Cursor and selection. The cursor can be right after the last byte.

    qint64 cursorOffset() const { return m_cursor; }
    int cursorDigit() const { return m_digit; }
    /// Move the cursor and clear the selection. This doesn't scroll the view.
    void setCursor(qint64 offset, int digit = 0);
    Range selection() const { return m_selection; }
    /// Select a range and put the cursor after it, without scrolling the view.
    void setSelection(const Range &range);
    void showOffset(qint64 offset, Show show = Show::Closest);

    qint64 topOffset() const { return m_topRow * m_bytesPerRow; }
    void setTopOffset(qint64 offset);

    /// Index of the area where typing takes place, or -1.
    int focusedArea() const { return m_focusedArea; }
    void setFocusedArea(int index);
    /// Base of the numbers in that area; 0 for text.
    int focusedBase() const;

    bool isOverwriting() const { return m_overwrite || !m_buffer->isResizable(); }
    void setOverwriting(bool overwrite);

    /// Whether to highlight other occurrences of the selected bytes.
    void setHighlightMatches(bool highlight);

    int bytesPerRow() const { return m_bytesPerRow; }
    int visibleRows() const;
    /// Where a byte is shown in an area, in coordinates of the viewport.
    QRect byteRect(int area, qint64 offset) const;

    /// Replace the selected bytes and put the cursor after the new ones.
    void replaceSelection(const QByteArray &data);

    bool canCut() const { return !m_selection.isEmpty() && m_buffer->isResizable(); }

public slots:
    void undo();
    void redo();
    void cut();
    void copy();
    void paste();
    /// Delete the selection or the byte at the cursor.
    void deleteForward();
    /// Delete the selection or the byte before the cursor.
    void deleteBackward();
    void selectAll();

signals:
    void cursorMoved();
    void selectionChanged();
    void overwritingChanged();
    /// The user asked for the context menu at a global position.
    void menuRequested(const QPoint &globalPos);
    /// An operation could not be done.
    void failed(const QString &title, const QString &message);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void timerEvent(QTimerEvent *event) override;
    bool focusNextPrevChild(bool next) override;

private:
    /// A place that was clicked or reached with the keyboard: either a byte,
    /// when both offsets are the same, or the gap between two bytes.
    struct Position
    {
        qint64 first = -1;
        qint64 second = 0;
        int digit = 0;

        static Position byte(qint64 offset, int digit = 0) { return {offset, offset, digit}; }
        static Position gapBefore(qint64 offset, int digit = 0) { return {offset - 1, offset, digit}; }
        bool isGap() const { return first != second; }
    };

    struct AreaGeometry
    {
        int x = 0;
        int width = 0;
        int cellWidth = 0;
        int ascent = 0;
        QRawFont font;
        quint32 glyphs[128] = {}; ///< for the ASCII characters
    };

    struct VisibleData;

    void loadFonts();
    void updateGeometryAndScrollBars();
    int bestBytesPerRow(int width) const;
    int areaWidth(size_t index, int bytesPerRow) const;
    int contentWidth(int bytesPerRow) const;
    qint64 rowCount() const { return m_buffer->size() / m_bytesPerRow + 1; }
    qint64 maxTopRow() const { return qMax<qint64>(0, rowCount() - visibleRows()); }
    void setTopRow(qint64 row);
    void updateScrollBar();
    void bufferChanged();

    void paintNumbers(QPainter &p, size_t index, const VisibleData &data) const;
    void paintOffsets(QPainter &p, size_t index, const VisibleData &data) const;
    void paintCursor(QPainter &p) const;

    int areaAt(int x) const;
    Position positionAt(int area, const QPoint &point) const;
    void dragTo(const QPoint &point);
    void applyPositions(Show show);
    bool handleMoveKey(QKeyEvent *event);
    bool typeCharacter(QChar c);
    void cycleArea(int step);

    void updateCursorAndSelection(qint64 cursor, int digit, const Range &selection);
    void finishEdit(qint64 cursor, int digit, const CursorState &state);
    void deleteSelection();

    ByteBuffer *const m_buffer;
    HexLayout m_layout;
    std::vector<AreaGeometry> m_geometry;
    int m_rowHeight = 1;
    int m_bytesPerRow = 1;
    int m_offsetBytes = 4;
    qint64 m_topRow = 0;
    qint64 m_scrollStep = 1; ///< rows for each unit of the scroll bar
    bool m_updatingScrollBar = false;
    bool m_updatingGeometry = false;
    int m_wheelRemainder = 0;

    qint64 m_cursor = 0;
    int m_digit = 0;
    Range m_selection;
    int m_focusedArea = -1;
    bool m_overwrite = false;
    bool m_highlightMatches = true;

    Position m_anchor; ///< where the selection starts
    Position m_active; ///< where it ends, following the mouse or the keyboard
    int m_dragArea = -1;
    QPoint m_dragPoint;
    QBasicTimer m_dragTimer;
};
