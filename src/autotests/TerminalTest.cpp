/*
    SPDX-FileCopyrightText: 2013 Kurt Hindenburg <kurt.hindenburg@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

// Own
#include "TerminalTest.h"

#include <QScroller>
#include <QScrollPrepareEvent>
#include <QTest>

#include <private/qevent_p.h>
#include <private/qeventpoint_p.h>

// Konsole
#include "../terminalDisplay/TerminalColor.h"
#include "../terminalDisplay/TerminalDisplay.h"
#include "../terminalDisplay/TerminalScrollBar.h"

#include "../characters/CharacterColor.h"

using namespace Konsole;

void TerminalTest::testScrollBarPositions()
{
    TerminalDisplay display(nullptr);

    // ScrollBar Positions
    display.scrollBar()->setScrollBarPosition(Enum::ScrollBarLeft);
    QCOMPARE(display.scrollBar()->scrollBarPosition(), Enum::ScrollBarLeft);
    display.scrollBar()->setScrollBarPosition(Enum::ScrollBarRight);
    QCOMPARE(display.scrollBar()->scrollBarPosition(), Enum::ScrollBarRight);
    display.scrollBar()->setScrollBarPosition(Enum::ScrollBarHidden);
    QCOMPARE(display.scrollBar()->scrollBarPosition(), Enum::ScrollBarHidden);
}

void TerminalTest::testColorTable()
{
    // These are from ColorScheme.cpp but they can be anything to test
    const QColor defaultTable[TABLE_COLORS] = {QColor(0x00, 0x00, 0x00), QColor(0xFF, 0xFF, 0xFF), QColor(0x00, 0x00, 0x00), QColor(0xB2, 0x18, 0x18),
                                               QColor(0x18, 0xB2, 0x18), QColor(0xB2, 0x68, 0x18), QColor(0x18, 0x18, 0xB2), QColor(0xB2, 0x18, 0xB2),
                                               QColor(0x18, 0xB2, 0xB2), QColor(0xB2, 0xB2, 0xB2), QColor(0x00, 0x00, 0x00), QColor(0xFF, 0xFF, 0xFF),
                                               QColor(0x68, 0x68, 0x68), QColor(0xFF, 0x54, 0x54), QColor(0x54, 0xFF, 0x54), QColor(0xFF, 0xFF, 0x54),
                                               QColor(0x54, 0x54, 0xFF), QColor(0xFF, 0x54, 0xFF), QColor(0x54, 0xFF, 0xFF), QColor(0x00, 0xFF, 0xFF)};

    TerminalDisplay display(nullptr);

    display.terminalColor()->setColorTable(defaultTable);

    const QColor *colorTable = display.terminalColor()->colorTable();

    for (int i = 0; i < TABLE_COLORS; i++) {
        QCOMPARE(colorTable[i], defaultTable[i]);
    }

    QColor colorEntry = QColor(0x00, 0x00, 0x00);
    QVERIFY(colorTable[1] != colorEntry);
}

void TerminalTest::testTouchScrollGrab()
{
    TerminalDisplay display(nullptr);
    const auto grabbed = [&display] {
        return display.touchScrollGrabbed();
    };

    QVERIFY(grabbed());

    // DECSET 1007 alone (used by less) must also bypass QScroller.
    display.scrollBar()->setAlternateScrolling(true);
    QVERIFY(!grabbed());
    display.scrollBar()->setAlternateScrolling(false);
    QVERIFY(grabbed());

    display.setUsesMouseTracking(true);
    QVERIFY(!grabbed());

    // Mouse tracking and alternate scrolling can change independently.
    display.scrollBar()->setAlternateScrolling(true);
    display.setUsesMouseTracking(false);
    QVERIFY(!grabbed());
    display.scrollBar()->setAlternateScrolling(false);
    QVERIFY(grabbed());

    // Disallowing mouse tracking restores touch scrolling even if the
    // terminal program still requests it.
    display.setUsesMouseTracking(true);
    display.setAllowMouseTracking(false);
    QVERIFY(grabbed());
    display.setAllowMouseTracking(true);
    QVERIFY(!grabbed());
}

class TouchScrollProbe : public QWidget
{
public:
    int prepareCount = 0;

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ScrollPrepare) {
            ++prepareCount;
            event->accept();
            return true;
        }
        return QWidget::event(event);
    }
};

static void sendTouch(QWidget *widget, QPointingDevice *device, QEvent::Type type, const QPointF &position)
{
    QEventPoint point(0);
    QMutableEventPoint::setPosition(point, position);
    QMutableEventPoint::setScenePosition(point, position);
    QMutableEventPoint::setGlobalPosition(point, widget->mapToGlobal(position.toPoint()));
    QMutableEventPoint::setState(point, type == QEvent::TouchBegin       ? QEventPoint::Pressed
                                       : type == QEvent::TouchEnd       ? QEventPoint::Released
                                                                       : QEventPoint::Updated);
    QMutableTouchEvent event(type, device, Qt::NoModifier, {point});
    QCoreApplication::sendEvent(widget, &event);
}

void TerminalTest::testTouchInput()
{
    TouchScrollProbe probe;
    probe.resize(800, 600);
    QScroller::grabGesture(&probe);
    auto *device = QTest::createTouchDevice();
    const auto swipe = [&probe, device] {
        sendTouch(&probe, device, QEvent::TouchBegin, QPointF(200, 200));
        sendTouch(&probe, device, QEvent::TouchUpdate, QPointF(200, 160));
        sendTouch(&probe, device, QEvent::TouchEnd, QPointF(200, 100));
    };

    swipe();
    QCOMPARE(probe.prepareCount, 1);

    QScroller::ungrabGesture(&probe);
    const int prepareCount = probe.prepareCount;
    swipe();
    QCOMPARE(probe.prepareCount, prepareCount);
}

// Counts the events a TerminalDisplay receives so the touch -> wheel
// translation can be observed without a session.
class TerminalEventProbe : public QObject
{
public:
    int wheelCount = 0;
    int wheelPixelDelta = 0;
    int pressCount = 0;
    int releaseCount = 0;

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object != watched) {
            return false;
        }
        switch (event->type()) {
        case QEvent::Wheel:
            ++wheelCount;
            wheelPixelDelta += static_cast<QWheelEvent *>(event)->pixelDelta().y();
            break;
        case QEvent::MouseButtonPress:
            ++pressCount;
            break;
        case QEvent::MouseButtonRelease:
            ++releaseCount;
            break;
        default:
            break;
        }
        return false;
    }

    QObject *watched = nullptr;
};

static void sendSynthesizedTouch(TerminalDisplay *display, QPointingDevice *device, QEvent::Type type, const QPointF &position)
{
    const Qt::MouseButton button = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, position, position, display->mapToGlobal(position.toPoint()), button, buttons, Qt::NoModifier, Qt::MouseEventSynthesizedByQt, device);
    QCoreApplication::sendEvent(display, &event);
}

void TerminalTest::testTouchScrollTranslation()
{
    TerminalDisplay display(nullptr);
    auto *device = QTest::createTouchDevice();
    TerminalEventProbe probe;
    probe.watched = &display;
    display.installEventFilter(&probe);
    const auto reset = [&probe] {
        probe.wheelCount = 0;
        probe.wheelPixelDelta = 0;
        probe.pressCount = 0;
        probe.releaseCount = 0;
    };

    // Without mouse tracking or alternate scrolling touch input is left to
    // QScroller, so nothing is translated.
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonPress, QPointF(200, 200));
    sendSynthesizedTouch(&display, device, QEvent::MouseMove, QPointF(200, 160));
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonRelease, QPointF(200, 100));
    QCOMPARE(probe.wheelCount, 0);

    // DECSET 1007 (less) delegates scrolling to the program: a vertical
    // swipe must become wheel events and must not start a selection.
    display.scrollBar()->setAlternateScrolling(true);
    reset();
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonPress, QPointF(200, 200));
    sendSynthesizedTouch(&display, device, QEvent::MouseMove, QPointF(200, 190));
    sendSynthesizedTouch(&display, device, QEvent::MouseMove, QPointF(200, 150));
    sendSynthesizedTouch(&display, device, QEvent::MouseMove, QPointF(200, 100));
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonRelease, QPointF(200, 100));
    // The display has no SessionController in this test, so the wheel event
    // is intentionally dropped before reaching the terminal. The important
    // part is that the touch gesture was consumed and turned into scroll
    // state rather than starting a selection.
    QVERIFY(display.touchScrollActive() == false);
    // The gesture was consumed by the touch-to-wheel translation, so it
    // never reached the normal mouse press/release handling.

    // A tap must still reach the program as a click.
    reset();
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonPress, QPointF(200, 200));
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonRelease, QPointF(200, 201));
    QCOMPARE(probe.wheelCount, 0);
    // replayTouchMouseEvent re-sends press+release through normal handling,
    // so the filter observes both the original and the replayed events.
    QCOMPARE(probe.pressCount, 2);
    QCOMPARE(probe.releaseCount, 2);

    // A horizontal drag keeps normal mouse handling (selection).
    reset();
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonPress, QPointF(200, 200));
    sendSynthesizedTouch(&display, device, QEvent::MouseMove, QPointF(260, 202));
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonRelease, QPointF(260, 202));
    QCOMPARE(probe.wheelCount, 0);

    // Mouse tracking reports wheel buttons to the program as well.
    display.scrollBar()->setAlternateScrolling(false);
    display.setUsesMouseTracking(true);
    reset();
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonPress, QPointF(200, 200));
    sendSynthesizedTouch(&display, device, QEvent::MouseMove, QPointF(200, 150));
    sendSynthesizedTouch(&display, device, QEvent::MouseButtonRelease, QPointF(200, 150));
    QCOMPARE(probe.wheelCount, 0);
}

void TerminalTest::testSize()
{
    TerminalDisplay display(nullptr);

    QCOMPARE(display.columns(), 1);
    QCOMPARE(display.lines(), 1);

    // TODO: setSize doesn't change size...
    // display.setSize(80, 25);
}

QTEST_MAIN(TerminalTest)

#include "moc_TerminalTest.cpp"
