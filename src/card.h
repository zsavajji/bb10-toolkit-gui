// A rounded section in the System Settings manner. Painted, not styled with a stylesheet: a stylesheet
// anywhere routes every widget through Qt's stylesheet style, which loses native details on macOS.
// Filled like item views' alternate rows: a light grey on white, a faint white over dark. Read at paint
// time, so it follows light/dark switches.
#pragma once

#include <QApplication>
#include <QFrame>
#include <QPainter>

class Card : public QFrame {
public:
    using QFrame::QFrame;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QApplication::palette("QAbstractItemView").color(QPalette::AlternateBase));
        p.drawRoundedRect(rect(), 10, 10);
    }
};
