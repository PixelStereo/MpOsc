#pragma once

#include "Signals.h"

#include <Interactions.h>
#include <pxs/FilterEditor.h>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <memory>
#include <optional>
#include <vector>

using pxs::interaction::InteractionFilter;                // the filters of pxs-core, as this application names them
using pxs::interaction::MathOp;
using InteractionStage = pxs::core::interaction::Stage; // one filter of a chain

// A signal's chain of filters: the interaction filters of pxs (Attack Release, Average, Hold, Math…), one after the other,
// whatever the type of the signal is. A switch goes in as 0 or 1 and comes out on from 0.5, a count comes out rounded.
using FilterChain = pxs::filterview::FilterChain;

// The filters that mean something for this signal (the filters over time suit every type; the others, the type they suit)
std::vector<InteractionFilter> filtersOffered(const QString &address);
// What the filter editor needs to know about a signal: its range, how a value is sent and read, the filters that suit it, and its Invert
pxs::filterview::Signal filterSignal(const QString &address);

// What "Invert" is for this signal: 1 − x for a switch or a measure of 0 to 1, −x for an angle or a depth, 2 − x for the hands count
FilterChain invertChain(const QString &address);
// An angle (head yaw, pitch, roll) is in degrees, not in 0 to 1
bool isAngle(const QString &address);

// A chain as saved in the settings (JSON in one value); a text that is not one gives no filter
QString chainToText(const FilterChain &chain);
FilterChain chainFromText(const QString &text);

// What a filtered value is for the signal's type, as OSC and the namespace say it: a bool, an int, a double
QVariant signalValue(SignalType type, double value);

// The text of a value of a signal: on / off, a count, a measure (in degrees for an angle)
QString signalText(SignalType type, bool angle, double value);
// Where a value is on a bar that runs from `minimum` to `maximum` (0 to 1000 for a measure, 0 to 2 for a count, the degrees of an angle)
int signalLevel(SignalType type, bool angle, int minimum, int maximum, double value);

// One signal's chain, running on pxs-core's filters (pxs::core::filter::Chain): its value goes in, the filtered value comes out
class SignalFilter {
public:
    void setChain(FilterChain chain);
    const FilterChain &chain() const;
    // A new value of the signal, `dt` seconds after the last; the value after the chain
    double step(double raw, double dt);
    void reset() { runtime = pxs::core::filter::Chain(); }
    // The value after each filter of the chain, as pxs-core gives it: shown for the signal being looked at only
    void setTraced(bool on) { trace = on; }
    bool traced() const { return trace; }
    const std::vector<double> &afterEach() const;

private:
    // Copies of a row share immutable curves and their views, never runtime state.
    struct Prepared;
    std::shared_ptr<const Prepared> prepared;
    pxs::core::filter::Chain runtime;
    bool trace = false;
};
