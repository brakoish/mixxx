// SPDX-License-Identifier: GPL-2.0-or-later
#include "widget/decklabbrowsedock.h"

#include <QCoreApplication>
#include <QGridLayout>
#include <QLocale>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <utility>

namespace decklab {

namespace {
QString translate(const char* text) {
    return QCoreApplication::translate("DeckLabBrowse", text);
}
QString dash() {
    return QStringLiteral("—");
}
} // namespace

DockDeck dockDeckFrom(const DeckLabStripState& state) {
    DockDeck deck;
    deck.deck = state.deck;
    deck.loaded = state.loaded;
    deck.playing = state.loaded && state.playing;
    deck.cue = state.loaded && state.cue;
    deck.endWarning = state.endWarning;
    if (!state.loaded) {
        return deck;
    }
    deck.title = state.title.trimmed();
    deck.key = state.key == dash() ? QString() : state.key;
    bool ok = false;
    const double bpm = state.bpm.toDouble(&ok);
    deck.bpm = ok && std::isfinite(bpm) && bpm > 0 ? QLocale().toString(bpm, 'f', 1) : QString();
    deck.remaining = state.remaining == dash() ? QString() : state.remaining;
    return deck;
}

DockWord dockWord(const DockDeck& deck) {
    if (!deck.loaded) {
        return DockWord::Empty;
    }
    if (deck.playing) {
        return DockWord::OnAir;
    }
    return deck.cue ? DockWord::Cued : DockWord::Paused;
}

QString dockWordText(DockWord word) {
    switch (word) {
    case DockWord::Empty:
        return translate("Empty");
    case DockWord::Cued:
        return translate("Cued");
    case DockWord::Paused:
        return translate("Paused");
    case DockWord::OnAir:
        return translate("On air");
    }
    return {};
}

QString dockLoadLine(const DockDeck& deck) {
    if (!deck.loaded) {
        return translate("empty deck");
    }
    return deck.title.isEmpty() ? translate("replaces the loaded track") : translate("replaces %1").arg(deck.title);
}

} // namespace decklab

using namespace decklab;

DeckLabDockTile::DeckLabDockTile(const QString& text, QWidget* parent)
        : DeckLabActionButton(text, parent) {
    m_refusal.setSingleShot(true);
    QObject::connect(&m_refusal, &QTimer::timeout, this, [this] {
        m_refusing = false;
        update();
    });
}

void DeckLabDockTile::setDeckState(const DockDeck& state) {
    if (m_state == state) {
        return;
    }
    m_state = state;
    update();
}

void DeckLabDockTile::setLoadReady(bool ready) {
    if (m_loadReady == ready) {
        return;
    }
    m_loadReady = ready;
    update();
}

void DeckLabDockTile::showRefusal(int milliseconds) {
    m_refusing = true;
    m_refusal.start(milliseconds);
    update();
}

void DeckLabDockTile::setFlash(bool flash) {
    if (m_flash == flash) {
        return;
    }
    m_flash = flash;
    if (m_state.endWarning) {
        update();
    }
}

void DeckLabDockTile::pinHeight(int height) {
    // The surface style sheet's QPushButton min-height would win over a
    // fixed height: pin it in the button's own sheet too.
    setFixedHeight(height);
    const QString sheet = QStringLiteral("min-height:%1px;max-height:%1px;padding-top:0px;padding-bottom:0px;")
                                  .arg(height - 2);
    if (styleSheet() != sheet) {
        setStyleSheet(sheet);
    }
}

void DeckLabDockTile::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), colors::ground);
    if (deck() > 0) {
        paintDeck(painter);
    } else {
        paintAction(painter);
    }
}

void DeckLabDockTile::paintAction(QPainter& painter) {
    // Sampler pad mode: "Load pad 5 / Sampler" and "Cancel / Back to pads".
    const bool enabled = isEnabled();
    const bool ready = tone() == Tone::Ready && enabled;
    const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(ready ? colors::ink : colors::edge, ready ? 2 : 1));
    painter.setBrush(isDown() || ready ? colors::raise : colors::ground);
    painter.drawRoundedRect(frame.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
    const QFont primary = strongFont(font());
    const QFont secondary = secondaryFont(font());
    const QFontMetrics primaryMetrics(primary);
    const QFontMetrics secondaryMetrics(secondary);
    const int left = 14;
    const int right = width() - 12;
    const bool twoLines = !detail().isEmpty() && height() >= primaryMetrics.height() + secondaryMetrics.height() + 6;
    const int top = twoLines ? (height() - primaryMetrics.height() - secondaryMetrics.height()) / 2
                             : (height() - primaryMetrics.height()) / 2;
    int textRight = right;
    if (ready) {
        paintGlyph(painter, QRectF(right - 14, top + (primaryMetrics.height() - 14) / 2.0, 14, 14), Glyph::Chevron, colors::ink);
        textRight -= 22;
    }
    painter.setFont(primary);
    painter.setPen(enabled ? colors::ink : colors::dim);
    painter.drawText(QRect(left, top, std::max(0, textRight - left), primaryMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
            primaryMetrics.elidedText(text().toUpper(), Qt::ElideRight, std::max(0, textRight - left)));
    if (twoLines) {
        painter.setFont(secondary);
        painter.setPen(enabled ? (ready ? colors::ink : colors::muted) : colors::dim);
        painter.drawText(QRect(left, top + primaryMetrics.height(), std::max(0, right - left), secondaryMetrics.height()),
                Qt::AlignLeft | Qt::AlignVCenter,
                secondaryMetrics.elidedText(detail(), Qt::ElideRight, std::max(0, right - left)));
    }
}

DeckLabDockTile::RowOne DeckLabDockTile::rowOne() const {
    // r8-browse-fix: row one carries what the DJ reads while the music
    // plays: the badge and state word on the left, the time left on the
    // right and key · BPM just left of it, in white at nearly the time's
    // size. A tile ready to load keeps key · BPM left of LOAD where it fits.
    // On a narrow tile (four decks, ~195 px) the state word (ON AIR) and the
    // time come first; then key · BPM if it fits, else the key alone (a few
    // characters, and the one fact sync cannot fix), else nothing. Row two
    // keeps the title (or what a load replaces) at its full width.
    RowOne out;
    const DockDeck& state = m_state;
    const bool onAir = tone() == Tone::OnAir || (state.loaded && state.playing);
    const DockWord word = onAir ? DockWord::OnAir : dockWord(state);
    const bool ready = m_loadReady && isEnabled() && !onAir;
    const bool compact = width() < 240;
    const bool tall = height() >= 60;
    const int left = 14;
    const int right = width() - 10;
    const int top = tall ? 8 : 5;
    const int rowHeight = 22;
    out.ready = ready;
    out.top = top;
    out.badge = QRectF(left, top + 1, 22, 20);
    int x = static_cast<int>(out.badge.right()) + 8;

    const QFontMetrics wordMetrics(labelFont(font()));
    const int wordWidth = wordMetrics.horizontalAdvance(dockWordText(word));
    const QString loadText = translate("Load").toUpper();
    const int loadWidth = QFontMetrics(strongFont(font())).horizontalAdvance(loadText);
    // A narrow tile ready to load says LOAD instead of its state word when
    // both do not fit; the second line still says what it replaces.
    out.loadInWord = ready && compact && x + wordWidth + 10 + loadWidth + 14 > right;
    if (out.loadInWord) {
        out.word = QRectF(x, top, loadWidth + 1, rowHeight);
        x += loadWidth + 18;
    } else if (word == DockWord::OnAir) {
        // Only ON AIR uses live red, as an outline.
        out.word = QRectF(x, top + 1, wordWidth + 12, 20);
        x = static_cast<int>(out.word.right()) + 8;
    } else {
        out.word = QRectF(x, top, wordWidth + 2, rowHeight);
        x += wordWidth + 10;
    }

    // The right end of row one: the time left, or LOAD.
    const QFontMetrics timeMetrics(numberFont(font(), tall ? 18 : 16));
    const QRect line(0, top - 1, width(), rowHeight + 2);
    out.baseline = line.top() + (line.height() + timeMetrics.ascent() - timeMetrics.descent()) / 2;
    int metaRight = right;
    if (ready && !compact) {
        // LOAD across the tile's right side: a 44 px white-outlined target.
        out.pill = QRectF(right - 100, (height() - 44) / 2.0, 100, 44);
        metaRight = static_cast<int>(out.pill.left()) - 10;
    } else if (ready && !out.loadInWord) {
        // Narrow tiles: LOAD replaces the time on row one.
        if (right - 14 - loadWidth >= x) {
            out.load = QRect(right - 14 - loadWidth, top, loadWidth + 1, rowHeight);
            metaRight = out.load.left() - 10;
        }
    } else if (!ready && !state.remaining.isEmpty()) {
        const int timeWidth = timeMetrics.horizontalAdvance(state.remaining);
        if (right - timeWidth >= x) {
            out.time = QRect(right - timeWidth, top - 1, timeWidth + 1, rowHeight + 2);
            metaRight = out.time.left() - 10;
        }
    }

    // Key · BPM, right next to (left of) the time or LOAD.
    if (state.loaded) {
        QStringList candidates;
        if (!state.key.isEmpty() && !state.bpm.isEmpty()) {
            candidates << state.key + QStringLiteral(" · ") + state.bpm << state.key;
        } else if (!state.key.isEmpty()) {
            candidates << state.key;
        } else if (!state.bpm.isEmpty()) {
            candidates << state.bpm;
        }
        const QFontMetrics metaMetrics(numberFont(font(), tall ? 16 : 15));
        for (const QString& text : std::as_const(candidates)) {
            const int metaWidth = metaMetrics.horizontalAdvance(text);
            if (metaRight - metaWidth >= x) {
                out.meta = QRect(metaRight - metaWidth, top - 1, metaWidth + 1, rowHeight + 2);
                out.metaText = text;
                break;
            }
        }
    }
    return out;
}

void DeckLabDockTile::paintDeck(QPainter& painter) {
    const DockDeck& state = m_state;
    const RowOne one = rowOne();
    const bool onAir = tone() == Tone::OnAir || (state.loaded && state.playing);
    const DockWord word = onAir ? DockWord::OnAir : dockWord(state);
    const bool ready = one.ready;
    const QColor deckColor = deckLabDeckColor(deck());

    // Frame: line outline; ready to load = raised fill (B-29); a refused tap
    // on an on-air deck = live-red edge and wash, right where it was tapped.
    const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (m_refusing) {
        QColor wash = colors::onAir;
        wash.setAlpha(38);
        painter.setPen(QPen(colors::onAir, 2));
        painter.setBrush(wash);
        painter.drawRoundedRect(frame.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
    } else {
        painter.setPen(QPen(colors::edge, 1));
        painter.setBrush(ready ? (isDown() ? colors::raise.lighter(125) : colors::raise) : colors::ground);
        painter.drawRoundedRect(frame, 3, 3);
    }
    // Deck identity: the 6 px colour bar is always in full colour.
    painter.setPen(Qt::NoPen);
    painter.setBrush(deckColor);
    painter.drawRect(QRectF(1, 1, 6, height() - 2));

    const bool tall = height() >= 60;
    const int left = 14;
    const int right = width() - 10;
    const int rowHeight = 22;
    const int rowTwo = height() - (tall ? 28 : 25);

    // Row one: badge, state word (or LOAD), key · BPM, and the time left (or LOAD).
    painter.setBrush(deckColor);
    painter.drawRoundedRect(one.badge, 3, 3);
    painter.setFont(numberFont(font(), 15));
    painter.setPen(colors::ground);
    painter.drawText(one.badge, Qt::AlignCenter, QString::number(deck()));

    const QFont loadFont = strongFont(font());
    const QString loadText = translate("Load").toUpper();
    const int loadWidth = QFontMetrics(loadFont).horizontalAdvance(loadText);
    if (one.loadInWord) {
        painter.setFont(loadFont);
        painter.setPen(colors::ink);
        painter.drawText(one.word, Qt::AlignLeft | Qt::AlignVCenter, loadText);
        paintGlyph(painter, QRectF(one.word.left() + loadWidth + 3, one.top + 5, 12, 12), Glyph::Chevron, colors::ink);
    } else if (word == DockWord::OnAir) {
        painter.setFont(labelFont(font()));
        painter.setPen(QPen(colors::onAir, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(one.word.adjusted(0.75, 0.75, -0.75, -0.75), 3, 3);
        painter.setPen(colors::onAir);
        painter.drawText(one.word, Qt::AlignCenter, dockWordText(word));
    } else {
        painter.setFont(labelFont(font()));
        painter.setPen(colors::ink);
        painter.drawText(one.word, Qt::AlignLeft | Qt::AlignVCenter, dockWordText(word));
    }

    int lineRight = right;
    if (!one.pill.isNull()) {
        const QRectF& pill = one.pill;
        painter.setPen(QPen(colors::ink, 2));
        painter.setBrush(isDown() ? colors::ink : colors::ground);
        painter.drawRoundedRect(pill.adjusted(1, 1, -1, -1), 3, 3);
        painter.setFont(loadFont);
        painter.setPen(isDown() ? colors::ground : colors::ink);
        const qreal blockLeft = pill.center().x() - (loadWidth + 18) / 2.0;
        painter.drawText(QRectF(blockLeft, pill.top(), loadWidth + 2, pill.height()), Qt::AlignLeft | Qt::AlignVCenter,
                loadText);
        paintGlyph(painter, QRectF(blockLeft + loadWidth + 6, pill.center().y() - 6, 12, 12), Glyph::Chevron,
                isDown() ? colors::ground : colors::ink);
        lineRight = static_cast<int>(pill.left()) - 10;
    } else if (!one.load.isNull()) {
        painter.setFont(loadFont);
        painter.setPen(colors::ink);
        painter.drawText(one.load, Qt::AlignLeft | Qt::AlignVCenter, loadText);
        paintGlyph(painter, QRectF(right - 11, one.top + 5, 12, 12), Glyph::Chevron, colors::ink);
    } else if (!one.time.isNull()) {
        painter.setFont(numberFont(font(), tall ? 18 : 16));
        // The end-of-track warning blinks the time in live red.
        painter.setPen(state.endWarning && m_flash ? colors::onAir : colors::ink);
        painter.drawText(QPoint(one.time.left(), one.baseline), state.remaining);
    }
    if (!one.meta.isNull()) {
        // Key and BPM in white, never in a key colour that could read as
        // live red, on the time's baseline.
        painter.setFont(numberFont(font(), tall ? 16 : 15));
        painter.setPen(colors::ink);
        painter.drawText(QPoint(one.meta.left(), one.baseline), one.metaText);
    }

    // Row two: what loading would replace, the refusal, or the title, at
    // the tile's full width (key and BPM moved up to row one).
    const int lineLeft = left;
    const int lineWidth = std::max(0, lineRight - lineLeft);
    const QFont lineFont = secondaryFont(font());
    const QFontMetrics lineMetrics(lineFont);
    if (m_refusing) {
        painter.setFont(strongFont(font()));
        painter.setPen(colors::ink);
        painter.drawText(QRect(lineLeft, rowTwo, lineWidth, rowHeight), Qt::AlignLeft | Qt::AlignVCenter,
                QFontMetrics(strongFont(font())).elidedText(translate("On air. Pause it first."), Qt::ElideRight, lineWidth));
        return;
    }
    if (ready) {
        painter.setFont(lineFont);
        painter.setPen(colors::ink);
        painter.drawText(QRect(lineLeft, rowTwo, lineWidth, rowHeight), Qt::AlignLeft | Qt::AlignVCenter,
                lineMetrics.elidedText(dockLoadLine(state), Qt::ElideRight, lineWidth));
        return;
    }
    if (!state.loaded) {
        return;
    }
    const QFont titleFontRow = bodyFont(font());
    const QFontMetrics titleMetrics(titleFontRow);
    painter.setFont(titleFontRow);
    painter.setPen(colors::ink);
    painter.drawText(QRect(lineLeft, rowTwo, lineWidth, rowHeight), Qt::AlignLeft | Qt::AlignVCenter,
            titleMetrics.elidedText(state.title.isEmpty() ? translate("Untitled") : state.title, Qt::ElideRight, lineWidth));
}

DeckLabDeckDock::DeckLabDeckDock(QWidget* parent)
        : QWidget(parent) {
    m_grid = new QGridLayout(this);
    for (int slot = 0; slot < 4; ++slot) {
        m_tiles[slot] = new DeckLabDockTile(translate("Load %1").arg(slot + 1), this);
        m_tiles[slot]->setDeck(slot + 1);
    }
    relayout();
}

void DeckLabDeckDock::setArrangement(Arrangement arrangement) {
    if (m_arrangement == arrangement) {
        return;
    }
    m_arrangement = arrangement;
    relayout();
}

void DeckLabDeckDock::setShownCount(int count) {
    count = count > 2 ? 4 : 2;
    if (m_count == count) {
        return;
    }
    m_count = count;
    relayout();
}

void DeckLabDeckDock::relayout() {
    for (auto* tile : m_tiles) {
        m_grid->removeWidget(tile);
    }
    for (int column = 0; column < 4; ++column) {
        m_grid->setColumnStretch(column, 0);
    }
    const bool bar = m_arrangement == Arrangement::Bar;
    const int height = bar ? kBarTile : kPaneTile;
    if (bar) {
        m_grid->setContentsMargins(kGap, kGap, kGap, 0);
        m_grid->setHorizontalSpacing(kGap);
        m_grid->setVerticalSpacing(0);
    } else {
        m_grid->setContentsMargins(0, 0, 0, 0);
        m_grid->setHorizontalSpacing(6);
        m_grid->setVerticalSpacing(6);
    }
    const int columns = bar ? m_count : (m_count > 2 ? 2 : 1);
    for (int slot = 0; slot < 4; ++slot) {
        auto* tile = m_tiles[slot];
        const bool shown = slot < m_count;
        tile->pinHeight(height);
        if (shown) {
            m_grid->addWidget(tile, slot / columns, slot % columns);
        }
        tile->setVisible(shown);
    }
    for (int column = 0; column < columns; ++column) {
        m_grid->setColumnStretch(column, 1);
    }
    const int rows = (m_count + columns - 1) / columns;
    setFixedHeight(bar ? kGap + height : rows * height + (rows - 1) * 6);
}
