// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "HexView.h"

#include "Error.h"
#include "NumberFormat.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QGlyphRun>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QtMath>
#include <algorithm>
#include <limits>
#include <new>
#include <numeric>

static const char *const BytesMimeType = "application/octet-stream";

/// Longer selections are not searched for elsewhere in the view.
static const qint64 MaxHighlightedPattern = 512;

/// Text is only put on the clipboard for this many bytes. Beyond that it is
/// of little use and would take several times the memory of the bytes.
static const qint64 MaxClipboardText = 32 * 1024 * 1024;

namespace {
enum Highlight : char { Normal, PatternMatch, Selected };
}

/// The bytes that are being painted and how to highlight them.
struct HexView::VisibleData
{
    qint64 start = 0;
    QByteArray bytes;
    std::vector<Highlight> highlights;
    std::vector<char> joined; ///< whether a match goes on after the byte
};

HexView::HexView(ByteBuffer *buffer, QWidget *parent)
    : QAbstractScrollArea(parent), m_buffer(buffer)
{
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(buffer, &ByteBuffer::changed, this, &HexView::bufferChanged);

    setHexLayout(HexLayout::load(HexLayout::defaultPath()));
}

//
// Geometry
//

void HexView::setHexLayout(const HexLayout &layout)
{
    // Keep typing in the same kind of area, if there is still one.
    const bool hadFocus = m_focusedArea >= 0;
    const auto oldType = hadFocus ? m_layout.areas[size_t(m_focusedArea)].type : HexLayout::Area::Offset;
    m_layout = layout;
    m_focusedArea = -1;
    m_digit = 0;
    m_dragArea = -1;
    for (int pass = hadFocus ? 0 : 1; pass < 2 && m_focusedArea < 0; ++pass)
        for (size_t i = 0; i < layout.areas.size() && m_focusedArea < 0; ++i)
            if (layout.areas[i].showsData() && (pass == 1 || layout.areas[i].type == oldType))
                m_focusedArea = int(i);

    loadFonts();
    updateGeometryAndScrollBars();
    showOffset(m_cursor);
    emit cursorMoved();
}

void HexView::loadFonts()
{
    m_geometry.assign(m_layout.areas.size(), AreaGeometry());
    m_rowHeight = 1;
    int ascent = 0;
    for (size_t i = 0; i < m_geometry.size(); ++i) {
        AreaGeometry &g = m_geometry[i];
        const QFont font(m_layout.areas[i].font, viewport());
        g.font = QRawFont::fromFont(font);

        QString ascii;
        for (int c = 0; c < 128; ++c)
            ascii += QChar(c >= 32 && c < 127 ? c : '.');
        const QVector<quint32> glyphs = g.font.glyphIndexesForString(ascii);
        for (int c = 0; c < 128 && c < glyphs.size(); ++c)
            g.glyphs[c] = glyphs[c];

        const QVector<QPointF> advances = g.font.advancesForGlyphIndexes({g.glyphs[int('X')]});
        g.cellWidth = qMax(1, qRound(advances.value(0).x()));
        g.ascent = qCeil(g.font.ascent());
        ascent = qMax(ascent, g.ascent);
        m_rowHeight = qMax(m_rowHeight, g.ascent + qCeil(g.font.descent()));
    }
    // Text of different sizes is aligned at the baseline.
    for (AreaGeometry &g : m_geometry)
        g.ascent = ascent;
}

int HexView::areaWidth(size_t index, int bytesPerRow) const
{
    const HexLayout::Area &area = m_layout.areas[index];
    const int cell = m_geometry[index].cellWidth;
    switch (area.type) {
    case HexLayout::Area::Offset:
        return 2 * qMax(area.offsetBytes, m_offsetBytes) * cell;
    case HexLayout::Area::Separator:
        return cell;
    case HexLayout::Area::Ascii:
        return bytesPerRow * cell;
    default:
        // There is a gap between groups, but not after the last one.
        return (bytesPerRow * area.digitsPerByte() + (bytesPerRow - 1) / area.grouping) * cell;
    }
}

int HexView::contentWidth(int bytesPerRow) const
{
    int width = 0;
    for (size_t i = 0; i < m_layout.areas.size(); ++i)
        width += areaWidth(i, bytesPerRow);
    return width;
}

/// Find the highest number of bytes in a row that fits in the width, doesn't
/// break any groups and is not higher than what the layout allows.
int HexView::bestBytesPerRow(int width) const
{
    int step = 1;
    int limit = 4096;
    bool hasData = false;
    for (const HexLayout::Area &area : m_layout.areas) {
        if (!area.showsData())
            continue;
        hasData = true;
        step = qMin(std::lcm(step, area.grouping), limit);
        if (area.fixedBytesPerRow > 0)
            limit = qMin(limit, area.fixedBytesPerRow);
    }
    if (!hasData)
        return 16;
    if (step > limit)
        return limit; // the two can't be reconciled

    int best = step;
    for (int n = 2 * step; n <= limit && contentWidth(n) <= width; n += step)
        best = n;
    return best;
}

void HexView::updateGeometryAndScrollBars()
{
    if (m_updatingGeometry)
        return; // called again because of a scroll bar that has been shown or hidden
    m_updatingGeometry = true;

    m_offsetBytes = 4;
    while (m_offsetBytes < 8 && (m_buffer->size() >> (8 * m_offsetBytes)) > 0)
        ++m_offsetBytes;

    const qint64 oldTop = topOffset();
    const int barWidth = verticalScrollBar()->sizeHint().width()
        + (style()->styleHint(QStyle::SH_ScrollView_FrameOnlyAroundContents, nullptr, this)
               ? style()->pixelMetric(QStyle::PM_ScrollView_ScrollBarSpacing, nullptr, this) : 0);
    const int barHeight = horizontalScrollBar()->sizeHint().height();

    // Showing one of the scroll bars can make the other one necessary.
    bool vertical = false;
    bool horizontal = false;
    for (int i = 0; i < 3; ++i) {
        const int w = width() - (vertical ? barWidth : 0);
        m_bytesPerRow = bestBytesPerRow(w);
        horizontal = contentWidth(m_bytesPerRow) > w;
        const int h = height() - (horizontal ? barHeight : 0);
        vertical = vertical || rowCount() > qMax(1, h / m_rowHeight);
    }
    setVerticalScrollBarPolicy(vertical ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(horizontal ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);

    int x = 0;
    for (size_t i = 0; i < m_geometry.size(); ++i) {
        m_geometry[i].x = x;
        m_geometry[i].width = areaWidth(i, m_bytesPerRow);
        x += m_geometry[i].width;
    }
    horizontalScrollBar()->setRange(0, horizontal ? qMax(0, x - viewport()->width()) : 0);
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(m_geometry.empty() ? 1 : m_geometry[0].cellWidth);

    setTopRow(oldTop / m_bytesPerRow);
    m_updatingGeometry = false;
}

int HexView::visibleRows() const
{
    return qMax(1, viewport()->height() / m_rowHeight);
}

void HexView::setTopRow(qint64 row)
{
    m_topRow = qBound<qint64>(0, row, maxTopRow());
    updateScrollBar();
    viewport()->update();
}

void HexView::updateScrollBar()
{
    // The rows of huge files are more than a scroll bar can count.
    const qint64 max = maxTopRow();
    m_scrollStep = max / std::numeric_limits<int>::max() + 1;
    const int units = int((max + m_scrollStep - 1) / m_scrollStep);

    m_updatingScrollBar = true;
    QScrollBar *bar = verticalScrollBar();
    bar->setRange(0, units);
    bar->setPageStep(qMax(1, visibleRows() - 1));
    bar->setSingleStep(3);
    bar->setValue(m_topRow == max ? units : int(m_topRow / m_scrollStep));
    m_updatingScrollBar = false;
}

void HexView::scrollContentsBy(int dx, int dy)
{
    Q_UNUSED(dx)
    if (dy != 0 && !m_updatingScrollBar)
        m_topRow = qMin(verticalScrollBar()->value() * m_scrollStep, maxTopRow());
    viewport()->update();
}

void HexView::showOffset(qint64 offset, Show show)
{
    const qint64 row = offset / m_bytesPerRow;
    const int rows = visibleRows();

    if (show == Show::KeepRow) {
        const qint64 cursorRow = m_cursor / m_bytesPerRow - m_topRow;
        if (cursorRow >= 0 && cursorRow < rows) {
            setTopRow(row - cursorRow);
            return;
        }
        show = Show::Closest;
    }
    if (show == Show::Closest) {
        if (row < m_topRow)
            show = Show::AtTop;
        else if (row >= m_topRow + rows)
            show = Show::AtBottom;
    }

    if (show == Show::AtTop)
        setTopRow(row);
    else if (show == Show::AtBottom)
        setTopRow(row - rows + 1);
    else
        setTopRow(m_topRow);
}

void HexView::setTopOffset(qint64 offset)
{
    setTopRow(offset / m_bytesPerRow);
}

QRect HexView::byteRect(int area, qint64 offset) const
{
    const HexLayout::Area &a = m_layout.areas[size_t(area)];
    const AreaGeometry &g = m_geometry[size_t(area)];
    // Far away from what is visible, only the direction matters.
    const int row = int(qBound(qint64(-10000), offset / m_bytesPerRow - m_topRow, qint64(10000)));
    const int column = int(offset % m_bytesPerRow);
    const int gaps = a.type == HexLayout::Area::Ascii ? 0 : column / a.grouping;
    return QRect(g.x + (column * a.digitsPerByte() + gaps) * g.cellWidth - horizontalScrollBar()->value(),
                 row * m_rowHeight, a.digitsPerByte() * g.cellWidth, m_rowHeight);
}

void HexView::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateGeometryAndScrollBars();
}

void HexView::changeEvent(QEvent *event)
{
    QAbstractScrollArea::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        updateGeometryAndScrollBars();
}

void HexView::bufferChanged()
{
    const qint64 size = m_buffer->size();
    if (m_cursor > size || (!m_selection.isEmpty() && m_selection.end >= size))
        setCursor(qMin(m_cursor, size));
    updateGeometryAndScrollBars();
}

//
// Painting
//

namespace {

/// Collects characters and draws all those of the same colour at once.
class GlyphPainter
{
public:
    explicit GlyphPainter(const QRawFont &font) : m_font(font) {}

    void add(QRgb color, quint32 glyph, qreal x, qreal y)
    {
        if (m_runs.empty() || m_runs[m_last].color != color) {
            m_last = 0;
            while (m_last < m_runs.size() && m_runs[m_last].color != color)
                ++m_last;
            if (m_last == m_runs.size())
                m_runs.push_back(Run{color, {}, {}});
        }
        m_runs[m_last].glyphs.append(glyph);
        m_runs[m_last].positions.append(QPointF(x, y));
    }

    void paint(QPainter &p) const
    {
        for (const Run &run : m_runs) {
            QGlyphRun glyphRun;
            glyphRun.setRawFont(m_font);
            glyphRun.setGlyphIndexes(run.glyphs);
            glyphRun.setPositions(run.positions);
            p.setPen(QColor(run.color));
            p.drawGlyphRun(QPointF(0, 0), glyphRun);
        }
    }

private:
    struct Run
    {
        QRgb color;
        QVector<quint32> glyphs;
        QVector<QPointF> positions;
    };
    const QRawFont m_font;
    std::vector<Run> m_runs;
    size_t m_last = 0;
};

QColor mix(const QColor &color, int target, double amount)
{
    const auto channel = [&](int c) { return int(c + (target - c) * amount); };
    return QColor(channel(color.red()), channel(color.green()), channel(color.blue()));
}

} // namespace

void HexView::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), Qt::white);
    p.translate(-horizontalScrollBar()->value(), 0);

    VisibleData data;
    data.start = topOffset();
    data.bytes = m_buffer->read(data.start, qint64(visibleRows() + 1) * m_bytesPerRow);
    const qint64 count = data.bytes.size();
    data.highlights.assign(size_t(count), Normal);
    data.joined.assign(size_t(count), 0);

    if (m_highlightMatches && !m_selection.isEmpty() && m_selection.size() <= MaxHighlightedPattern) {
        const QByteArray pattern = m_buffer->read(m_selection.start, m_selection.size());
        const qint64 margin = pattern.size() - 1;
        const qint64 from = qMax<qint64>(0, data.start - margin);
        const QByteArray text = m_buffer->read(from, data.start - from + count + margin);
        qint64 marked = 0;
        for (qint64 i = text.indexOf(pattern); i >= 0; i = text.indexOf(pattern, int(i) + 1)) {
            const qint64 begin = from + i - data.start;
            for (qint64 j = qMax(marked, begin); j < qMin(count, begin + pattern.size()); ++j) {
                data.highlights[size_t(j)] = PatternMatch;
                // Overlapping matches look like a single one.
                if (j > 0 && j > begin)
                    data.joined[size_t(j - 1)] = 1;
            }
            marked = qMax(marked, begin + pattern.size());
        }
    }
    const Range selected = m_selection.intersected(Range::ofLength(data.start, count));
    if (!selected.isEmpty())
        std::fill_n(data.highlights.begin() + (selected.start - data.start), selected.size(), Selected);

    for (size_t i = 0; i < m_layout.areas.size(); ++i) {
        const HexLayout::Area &area = m_layout.areas[i];
        const AreaGeometry &g = m_geometry[i];
        const QRect rect(g.x, 0, g.width, viewport()->height());
        p.fillRect(rect, area.normal[0][0].background);
        if (area.type == HexLayout::Area::Offset) {
            paintOffsets(p, i, data);
        } else if (area.type == HexLayout::Area::Separator) {
            const qint64 rows = qMin<qint64>(rowCount() - m_topRow, visibleRows() + 1);
            p.fillRect(g.x + g.cellWidth / 2, 0, 1, int(rows) * m_rowHeight, area.normal[0][0].foreground);
        } else {
            paintNumbers(p, i, data);
        }
    }
    if (m_selection.isEmpty())
        paintCursor(p);
}

void HexView::paintOffsets(QPainter &p, size_t index, const VisibleData &data) const
{
    const HexLayout::Area &area = m_layout.areas[index];
    const AreaGeometry &g = m_geometry[index];
    const int digits = g.width / g.cellWidth;
    GlyphPainter text(g.font);

    for (int row = 0; row <= visibleRows(); ++row) {
        const qint64 offset = data.start + qint64(row) * m_bytesPerRow;
        if (offset > m_buffer->size())
            break;
        const HexLayout::Area::Colors &colors = area.normal[(m_topRow + row) % 2][0];
        p.fillRect(g.x, row * m_rowHeight, g.width, m_rowHeight, colors.background);
        const QString s = NumberFormat::toString(offset, 16, false, !area.uppercase, digits);
        for (int i = 0; i < s.size(); ++i)
            text.add(colors.foreground.rgb(), g.glyphs[s[i].unicode()], g.x + i * g.cellWidth,
                     row * m_rowHeight + g.ascent);
    }
    text.paint(p);
}

void HexView::paintNumbers(QPainter &p, size_t index, const VisibleData &data) const
{
    const HexLayout::Area &area = m_layout.areas[index];
    const AreaGeometry &g = m_geometry[index];
    const bool isText = area.type == HexLayout::Area::Ascii;
    const int digits = area.digitsPerByte();
    const int base = area.base();
    const char *const digitChars = area.uppercase ? "0123456789ABCDEF" : "0123456789abcdef";

    // Colours for each parity of the row and kind of highlight.
    HexLayout::Area::Colors highlighted[2][3];
    const QColor themeText = palette().color(QPalette::Active, QPalette::HighlightedText);
    const QColor themeBack = palette().color(QPalette::Active, QPalette::Highlight);
    const auto choose = [](const QColor &color, const QColor &fallback) {
        return color.isValid() ? color : fallback;
    };
    for (int parity = 0; parity < 2; ++parity) {
        highlighted[parity][Selected] = {choose(area.selection[parity].foreground, themeText),
                                         choose(area.selection[parity].background, themeBack)};
        highlighted[parity][PatternMatch] = {
            choose(area.patternMatch[parity].foreground, mix(themeText, 0, 0.6)),
            choose(area.patternMatch[parity].background, mix(themeBack, 255, 0.6))};
    }

    GlyphPainter text(g.font);
    const qint64 count = data.bytes.size();
    for (qint64 i = 0; i < count; ++i) {
        const int row = int(i / m_bytesPerRow);
        const int column = int(i % m_bytesPerRow);
        const int parity = int((m_topRow + row) % 2);
        const int group = isText ? 0 : column / area.grouping;
        const int x = g.x + (column * digits + group) * g.cellWidth;
        const int y = row * m_rowHeight;
        const Highlight highlight = data.highlights[size_t(i)];
        const HexLayout::Area::Colors &colors = highlight == Normal ? area.normal[parity][group % 2]
                                                                    : highlighted[parity][highlight];

        p.fillRect(x, y, digits * g.cellWidth, m_rowHeight, colors.background);
        // The gap before the byte belongs to a highlight if it is in the middle of it.
        if (!isText && column > 0 && column % area.grouping == 0) {
            const Highlight previous = data.highlights[size_t(i - 1)];
            QColor gap = area.normal[parity][0].background;
            if (highlight == Selected && previous == Selected)
                gap = highlighted[parity][Selected].background;
            else if (data.joined[size_t(i - 1)])
                gap = highlighted[parity][PatternMatch].background;
            p.fillRect(x - g.cellWidth, y, g.cellWidth, m_rowHeight, gap);
        }

        const QRgb color = colors.foreground.rgb();
        int value = quint8(data.bytes[int(i)]);
        if (isText) {
            text.add(color, g.glyphs[value < 128 ? value : '.'], x, y + g.ascent);
            continue;
        }
        for (int d = digits - 1; d >= 0; --d) {
            text.add(color, g.glyphs[int(digitChars[value % base])], x + d * g.cellWidth, y + g.ascent);
            value /= base;
        }
    }
    text.paint(p);
}

void HexView::paintCursor(QPainter &p) const
{
    const qint64 row = m_cursor / m_bytesPerRow - m_topRow;
    if (row < 0 || row > visibleRows())
        return;
    const QColor color = hasFocus() ? QColor(Qt::red) : HexLayout::parseColor(QStringLiteral("gray"));
    for (int i = 0; i < int(m_layout.areas.size()); ++i) {
        if (!m_layout.areas[size_t(i)].showsData())
            continue;
        const QRect r = byteRect(i, m_cursor).translated(horizontalScrollBar()->value(), 0);
        p.fillRect(r.x(), r.bottom() - 1, r.width(), 2, color);
        if (i == m_focusedArea)
            p.fillRect(r.x() + m_digit * m_geometry[size_t(i)].cellWidth, r.y(), 1, r.height() - 2, color);
    }
}

//
// Cursor and selection
//

void HexView::updateCursorAndSelection(qint64 cursor, int digit, const Range &selection)
{
    const bool cursorChanged = cursor != m_cursor || digit != m_digit;
    const bool selectionDiffers = selection != m_selection;
    m_cursor = cursor;
    m_digit = digit;
    m_selection = selection;
    if (cursorChanged || selectionDiffers)
        viewport()->update();
    if (cursorChanged)
        emit cursorMoved();
    if (selectionDiffers)
        emit selectionChanged();
}

void HexView::setCursor(qint64 offset, int digit)
{
    offset = qBound<qint64>(0, offset, m_buffer->size());
    const int digits = m_focusedArea < 0 ? 1 : m_layout.areas[size_t(m_focusedArea)].digitsPerByte();
    digit = qBound(0, digit, digits - 1);
    m_anchor = m_active = Position::gapBefore(offset, digit);
    updateCursorAndSelection(offset, digit, Range());
}

void HexView::setSelection(const Range &range)
{
    const Range valid = range.intersected(Range::ofLength(0, m_buffer->size()));
    if (valid.isEmpty()) {
        setCursor(m_cursor, m_digit);
        return;
    }
    m_anchor = Position::gapBefore(valid.start);
    m_active = Position::gapBefore(valid.end + 1);
    updateCursorAndSelection(valid.end + 1, 0, valid);
}

void HexView::selectAll()
{
    setSelection(Range::ofLength(0, m_buffer->size()));
}

/// Set the cursor and the selection according to m_anchor and m_active.
void HexView::applyPositions(Show show)
{
    const qint64 size = m_buffer->size();
    const auto validRange = [&](qint64 first, qint64 last) {
        return Range(first, last).intersected(Range::ofLength(0, size));
    };

    if (m_anchor.first == m_active.first && m_anchor.second == m_active.second) {
        const qint64 cursor = qMin(m_active.second, size);
        showOffset(cursor, show);
        updateCursorAndSelection(cursor, m_active.digit, Range());
    } else if (m_anchor.second <= m_active.first) {
        // Go on from after the last byte if the keyboard is used next.
        m_active.second = m_active.first + 1;
        const qint64 cursor = qMin(m_active.second, size);
        const Range selection = validRange(m_anchor.second, m_active.first);
        showOffset(cursor, show);
        updateCursorAndSelection(cursor, 0, selection);
    } else {
        const qint64 cursor = qMin(m_active.second, size);
        const Range selection = validRange(m_active.second, m_anchor.first);
        showOffset(cursor, show);
        updateCursorAndSelection(cursor, 0, selection);
    }
}

int HexView::focusedBase() const
{
    return m_focusedArea < 0 ? 16 : m_layout.areas[size_t(m_focusedArea)].base();
}

void HexView::setFocusedArea(int index)
{
    if (index == m_focusedArea || index < 0 || index >= int(m_layout.areas.size())
        || !m_layout.areas[size_t(index)].showsData())
        return;
    m_focusedArea = index;
    m_digit = qMin(m_digit, m_layout.areas[size_t(index)].digitsPerByte() - 1);
    viewport()->update();
    emit cursorMoved();
}

void HexView::cycleArea(int step)
{
    const int count = int(m_layout.areas.size());
    for (int i = 1; i <= count; ++i) {
        const int index = (m_focusedArea + i * step + (i + 1) * count) % count;
        if (m_layout.areas[size_t(index)].showsData()) {
            setFocusedArea(index);
            return;
        }
    }
}

void HexView::setOverwriting(bool overwrite)
{
    if (m_overwrite == overwrite)
        return;
    m_overwrite = overwrite;
    emit overwritingChanged();
}

void HexView::setHighlightMatches(bool highlight)
{
    m_highlightMatches = highlight;
    viewport()->update();
}

//
// Mouse
//

int HexView::areaAt(int x) const
{
    x += horizontalScrollBar()->value();
    for (size_t i = 0; i < m_geometry.size(); ++i)
        if (x >= m_geometry[i].x && x < m_geometry[i].x + m_geometry[i].width)
            return int(i);
    return -1;
}

HexView::Position HexView::positionAt(int index, const QPoint &point) const
{
    const HexLayout::Area &area = m_layout.areas[size_t(index)];
    const AreaGeometry &g = m_geometry[size_t(index)];

    // Go one row beyond the visible ones, so that dragging scrolls the view.
    int row = point.y() < 0 ? -1 : point.y() / m_rowHeight;
    row = qBound(m_topRow > 0 ? -1 : 0, row, visibleRows());
    qint64 offset = (m_topRow + row) * m_bytesPerRow;
    int digit = 0;
    bool inGap = false;

    if (area.showsData()) {
        const int cell = qBound(0, point.x() + horizontalScrollBar()->value() - g.x, g.width - 1) / g.cellWidth;
        const int digits = area.digitsPerByte();
        int column = cell;
        if (area.type != HexLayout::Area::Ascii) {
            const int groupCells = area.grouping * digits + 1;
            const int cellInGroup = cell % groupCells;
            inGap = cellInGroup == groupCells - 1;
            column = cell / groupCells * area.grouping
                + (inGap ? area.grouping - 1 : cellInGroup / digits);
            digit = inGap ? 0 : cellInGroup % digits;
        }
        offset += column;
    }

    if (offset >= m_buffer->size())
        return Position::byte(m_buffer->size());
    return inGap ? Position::gapBefore(offset + 1) : Position::byte(offset, digit);
}

void HexView::mousePressEvent(QMouseEvent *event)
{
    const int area = areaAt(event->pos().x());
    if (area < 0 || (event->button() != Qt::LeftButton && event->button() != Qt::RightButton))
        return;
    const Position position = positionAt(area, event->pos());

    if (event->button() == Qt::RightButton) {
        if (!m_selection.isEmpty())
            return; // the menu is about the selection
        m_anchor = m_active = position;
    } else {
        m_dragArea = area;
        m_dragPoint = event->pos();
        m_active = position;
        if (!(event->modifiers() & Qt::ShiftModifier))
            m_anchor = position;
    }
    setFocusedArea(area);
    applyPositions(Show::Closest);
}

void HexView::dragTo(const QPoint &point)
{
    m_active = positionAt(m_dragArea, point);
    applyPositions(Show::Closest);
}

void HexView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragArea < 0 || !(event->buttons() & Qt::LeftButton))
        return;
    m_dragPoint = event->pos();
    dragTo(m_dragPoint);
    const bool outside = m_dragPoint.y() < 0 || m_dragPoint.y() >= viewport()->height();
    if (!outside)
        m_dragTimer.stop();
    else if (!m_dragTimer.isActive())
        m_dragTimer.start(40, this);
}

void HexView::timerEvent(QTimerEvent *event)
{
    if (event->timerId() != m_dragTimer.timerId())
        QAbstractScrollArea::timerEvent(event);
    else if (m_dragArea >= 0)
        dragTo(m_dragPoint);
}

void HexView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_dragTimer.stop();
    m_dragArea = -1;
}

void HexView::wheelEvent(QWheelEvent *event)
{
    const QPoint delta = event->angleDelta();
    if (qAbs(delta.x()) > qAbs(delta.y())) {
        QCoreApplication::sendEvent(horizontalScrollBar(), event);
        return;
    }
    // Touchpads send many small movements.
    m_wheelRemainder += delta.y() * 3;
    const int rows = m_wheelRemainder / 120;
    m_wheelRemainder %= 120;
    if (rows != 0)
        setTopRow(m_topRow - rows);
    event->accept();
}

void HexView::contextMenuEvent(QContextMenuEvent *event)
{
    QPoint position = event->globalPos();
    if (event->reason() == QContextMenuEvent::Keyboard && m_focusedArea >= 0) {
        const QRect r = byteRect(m_focusedArea, m_cursor);
        position = viewport()->mapToGlobal(viewport()->rect().contains(r.bottomLeft()) ? r.bottomLeft() : QPoint());
    }
    emit menuRequested(position);
}

void HexView::focusInEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusInEvent(event);
    viewport()->update();
}

void HexView::focusOutEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusOutEvent(event);
    viewport()->update();
}

//
// Keyboard
//

bool HexView::focusNextPrevChild(bool)
{
    return false; // Tab goes to the next area
}

void HexView::keyPressEvent(QKeyEvent *event)
{
    if (m_focusedArea < 0) {
        event->ignore();
        return;
    }
    if (handleMoveKey(event))
        return;

    const bool plain = !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
    if (event->key() == Qt::Key_Insert && event->modifiers() == Qt::NoModifier)
        setOverwriting(!m_overwrite);
    else if (event->key() == Qt::Key_Tab && plain)
        cycleArea(1);
    else if (event->key() == Qt::Key_Backtab)
        cycleArea(-1);
    else if (event->key() == Qt::Key_Backspace && plain)
        deleteBackward();
    else if (plain && event->text().size() == 1 && typeCharacter(event->text().at(0)))
        ;
    else
        event->ignore();
}

bool HexView::handleMoveKey(QKeyEvent *event)
{
    if (event->modifiers() & (Qt::AltModifier | Qt::MetaModifier))
        return false;
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    const bool selecting = shift || !m_selection.isEmpty();
    const int digits = m_layout.areas[size_t(m_focusedArea)].digitsPerByte();
    const qint64 size = m_buffer->size();
    const qint64 page = qint64(m_bytesPerRow) * qMax(1, visibleRows() - 1);

    qint64 offset = selecting ? qMin(m_active.second, size) : m_cursor;
    int digit = selecting ? 0 : m_digit;
    Show show = Show::Closest;

    switch (event->key()) {
    case Qt::Key_Up:
        if (offset >= m_bytesPerRow)
            offset -= m_bytesPerRow;
        break;
    case Qt::Key_Down:
        offset = qMin(offset + m_bytesPerRow, size);
        break;
    case Qt::Key_Left:
        if (--digit < 0) {
            digit = offset > 0 ? digits - 1 : 0;
            offset = qMax<qint64>(0, offset - 1);
        }
        break;
    case Qt::Key_Right:
        if (shift || ++digit >= digits) {
            digit = offset < size ? 0 : digits - 1;
            offset = qMin(offset + 1, size);
        }
        break;
    case Qt::Key_PageUp:
        offset = qMax<qint64>(0, offset - page);
        show = Show::KeepRow;
        break;
    case Qt::Key_PageDown:
        offset = qMin(offset + page, size);
        show = Show::KeepRow;
        break;
    case Qt::Key_Home:
        offset = 0;
        digit = 0;
        show = Show::AtTop;
        break;
    case Qt::Key_End:
        offset = size;
        digit = 0;
        show = Show::AtBottom;
        break;
    default:
        return false;
    }

    if (shift) {
        // The keyboard moves between bytes, but the mouse selects from a byte.
        // Keep that byte if it is the last one of the selection.
        if (!m_anchor.isGap()) {
            const bool last = !m_selection.isEmpty() && m_active.second <= m_anchor.first;
            m_anchor = Position::gapBefore(m_anchor.first + (last ? 1 : 0));
        }
        m_active = Position::gapBefore(offset);
    } else {
        m_anchor = m_active = Position::gapBefore(offset, digit);
    }
    applyPositions(show);
    return true;
}

/// Type a character or digit in the focused area. Returns false if it makes
/// no sense there.
bool HexView::typeCharacter(QChar c)
{
    const HexLayout::Area &area = m_layout.areas[size_t(m_focusedArea)];
    const int digits = area.digitsPerByte();
    const int base = area.base();
    const qint64 size = m_buffer->size();
    const ushort code = c.unicode();

    int typed;
    if (base == 0) {
        if (code < 32 || code > 126)
            return false;
        typed = code;
    } else {
        bool ok = false;
        typed = code < 128 ? QString(c).toInt(&ok, base) : 0;
        if (!ok || !c.isLetterOrNumber())
            return false;
    }

    const bool replaceSelection = !m_selection.isEmpty();
    const qint64 offset = replaceSelection ? m_selection.start : m_cursor;
    const int digit = replaceSelection ? 0 : m_digit;
    const bool overwrite = !replaceSelection && offset < size && (isOverwriting() || digit > 0);

    // Put the digit in its place among those of the present byte.
    int value = typed;
    if (base != 0) {
        const int old = overwrite ? m_buffer->at(offset) : 0;
        int weight = 1;
        for (int i = digits - 1; i > digit; --i)
            weight *= base;
        value = old + (typed - old / weight % base) * weight;
        if (value > 255)
            return true; // e.g. 300 in a decimal area
    }

    const QByteArray data(1, char(value));
    const bool done = replaceSelection ? m_buffer->replace(m_selection, data)
        : overwrite ? m_buffer->replace(Range(offset, offset), data)
                    : m_buffer->insert(offset, data);
    if (done) {
        const bool nextByte = digit + 1 >= digits;
        const qint64 newCursor = nextByte ? offset + 1 : offset;
        const int newDigit = nextByte ? 0 : digit + 1;
        finishEdit(newCursor, newDigit, {m_cursor, digit, newCursor, newDigit});
    }
    return true;
}

//
// Editing
//

void HexView::finishEdit(qint64 cursor, int digit, const CursorState &state)
{
    m_buffer->setLastEditCursor(state);
    setCursor(cursor, digit);
    showOffset(cursor);
}

void HexView::undo()
{
    if (const auto state = m_buffer->undo()) {
        setCursor(state->undoOffset, state->undoDigit);
        showOffset(m_cursor);
    }
}

void HexView::redo()
{
    if (const auto state = m_buffer->redo()) {
        setCursor(state->redoOffset, state->redoDigit);
        showOffset(m_cursor);
    }
}

void HexView::copy()
{
    if (m_selection.isEmpty())
        return;
    auto *mime = new QMimeData;
    try {
        if (m_selection.size() > std::numeric_limits<int>::max() / 2)
            throw std::bad_alloc();
        const QByteArray bytes = m_buffer->read(m_selection.start, m_selection.size());
        mime->setData(QLatin1String(BytesMimeType), bytes);
        if (bytes.size() <= MaxClipboardText) {
            const int base = focusedBase();
            mime->setText(base == 0 ? QString::fromUtf8(bytes) : NumberFormat::bytesToString(bytes, base));
        }
    } catch (const std::bad_alloc &) {
        delete mime;
        emit failed(tr("Error Copying Data"), tr("The selection is too large to be put on the clipboard."));
        return;
    }
    QApplication::clipboard()->setMimeData(mime);
}

void HexView::cut()
{
    if (!canCut() || m_buffer->isBusy())
        return;
    copy();
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (mime && mime->data(QLatin1String(BytesMimeType)).size() == m_selection.size())
        deleteSelection();
}

void HexView::paste()
{
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime || m_buffer->isBusy())
        return;

    QByteArray data = mime->data(QLatin1String(BytesMimeType));
    if (data.isEmpty() && mime->hasText()) {
        // Numbers are understood in the base of the area.
        const QString text = mime->text();
        const int base = focusedBase();
        try {
            if (base != 0)
                data = NumberFormat::bytesFromString(text, base);
        } catch (const FormatError &) {
        }
        if (data.isEmpty())
            data = text.toUtf8();
    }
    if (data.isEmpty())
        return;

    const qint64 size = m_buffer->size();
    const qint64 oldCursor = m_cursor;
    Range target = m_selection;
    if (target.isEmpty() && isOverwriting() && m_cursor < size)
        target = Range(m_cursor, qMin(m_cursor + data.size(), size) - 1);
    const qint64 start = target.isEmpty() ? m_cursor : target.start;

    if (!m_buffer->isResizable()) {
        data.truncate(int(qMin<qint64>(target.size(), data.size())));
        target = Range::ofLength(start, data.size());
    }
    const bool done = target.isEmpty() ? m_buffer->insert(start, data) : m_buffer->replace(target, data);
    if (done)
        finishEdit(start + data.size(), 0, {oldCursor, 0, start + data.size(), 0});
}

void HexView::replaceSelection(const QByteArray &data)
{
    const qint64 start = m_selection.start;
    if (m_buffer->replace(m_selection, data))
        finishEdit(start + data.size(), 0, {start, 0, start + data.size(), 0});
}

void HexView::deleteSelection()
{
    const qint64 start = m_selection.start;
    const qint64 oldCursor = m_cursor;
    if (m_buffer->remove(m_selection))
        finishEdit(start, 0, {oldCursor, 0, start, 0});
}

void HexView::deleteForward()
{
    const CursorState state{m_cursor, m_digit, m_cursor, m_digit};
    if (!m_selection.isEmpty())
        deleteSelection();
    else if (m_cursor < m_buffer->size() && m_buffer->remove(Range(m_cursor, m_cursor)))
        finishEdit(state.redoOffset, state.redoDigit, state);
}

void HexView::deleteBackward()
{
    const CursorState state{m_cursor, m_digit, m_cursor - 1, m_digit};
    if (!m_selection.isEmpty())
        deleteSelection();
    else if (m_cursor > 0 && m_buffer->remove(Range(m_cursor - 1, m_cursor - 1)))
        finishEdit(state.redoOffset, state.redoDigit, state);
}
