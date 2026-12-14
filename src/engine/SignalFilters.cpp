#include "SignalFilters.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

bool isAngle(const QString &address) { return address.startsWith(QLatin1String("/face/head/")); }

std::vector<InteractionFilter> filtersOffered(const QString &address)
{
    using F = InteractionFilter;
    // Over time, for every type
    std::vector<F> offered = {F::Delay, F::Hold, F::Debounce, F::AutoReturn, F::Average, F::Envelope};
    const auto type = signalType(address);
    if (type == SignalType::Bool) {
        offered.push_back(F::Toggle);
        return offered;
    }
    offered.insert(offered.end(), {F::WeightedAverage, F::AttackRelease});
    if (type == SignalType::Float) offered.insert(offered.end(), {F::Damper, F::PulseDetection, F::Speed});
    offered.push_back(F::Math);
    // These work in 0 to 1: not for an angle or a count
    if (type == SignalType::Float && !isAngle(address)) offered.insert(offered.end(), {F::Remap, F::Clamp, F::Curve, F::Steps, F::Threshold, F::Toggle});
    return offered;
}

FilterChain invertChain(const QString &address)
{
    auto stage = [](MathOp op, double value) {
        auto s = InteractionStage::made(InteractionFilter::Math);
        s.name = "Invert";
        s.op = op;
        s.a = value;
        return s;
    };
    const auto type = signalType(address);
    if (type == SignalType::Int) return {stage(MathOp::Multiply, -1), stage(MathOp::Add, 2)};
    if (isAngle(address) || address.endsWith(QLatin1String("/z"))) return {stage(MathOp::Multiply, -1)};
    return {stage(MathOp::OneMinus, 0)};
}

QString chainToText(const FilterChain &chain)
{
    if (chain.empty()) return {};
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"filters", pxs::interaction::interactionFiltersToJson(chain)}}).toJson(QJsonDocument::Compact));
}

FilterChain chainFromText(const QString &text)
{
    if (text.isEmpty()) return {};
    return pxs::interaction::interactionFiltersFromJson(QJsonDocument::fromJson(text.toUtf8()).object());
}

QVariant signalValue(SignalType type, double value)
{
    if (type == SignalType::Bool) return value >= 0.5;
    if (type == SignalType::Int) return int(std::lround(value));
    return value;
}

struct SignalFilter::Prepared {
    FilterChain filters;
    std::vector<pxs::core::filter::StageView> views;

    explicit Prepared(FilterChain chain) : filters(std::move(chain))
    {
        views.reserve(filters.size());
        for (const auto &f : filters)
            views.push_back({f.kind, f.enabled, f.a, f.b, f.c, f.d, f.op, &f.curve});
    }
};

void SignalFilter::setChain(FilterChain chain)
{
    prepared = chain.empty() ? nullptr : std::make_shared<const Prepared>(std::move(chain));
}

const FilterChain &SignalFilter::chain() const
{
    static const FilterChain empty;
    return prepared ? prepared->filters : empty;
}

double SignalFilter::step(double raw, double dt)
{
    static const std::vector<pxs::core::filter::StageView> empty;
    runtime.input(raw);
    return runtime.step(prepared ? prepared->views : empty, dt).value_or(raw);
}

const std::vector<double> &SignalFilter::afterEach() const
{
    static const std::vector<double> none;
    const auto &stages = runtime.stageOutputs();
    return trace && stages.size() == chain().size() ? stages : none; // a chain just changed: nothing until its next step
}

QString signalText(SignalType type, bool angle, double value)
{
    if (type == SignalType::Bool) return value >= 0.5 ? QStringLiteral("on") : QStringLiteral("off");
    if (type == SignalType::Int) return QString::number(std::lround(value));
    return angle ? QString::number(value, 'f', 1) + QStringLiteral("°") : QString::number(value, 'f', 3);
}

int signalLevel(SignalType type, bool angle, int minimum, int maximum, double value)
{
    return int(std::lround(type == SignalType::Bool ? (value >= 0.5 ? 1000 : 0)
                           : type == SignalType::Int ? std::clamp(value, 0.0, 2.0)
                           : angle ? std::clamp(value, double(minimum), double(maximum))
                                   : 1000 * std::clamp(value, 0.0, 1.0)));
}

pxs::filterview::Signal filterSignal(const QString &address)
{
    pxs::filterview::Signal signal;
    const auto type = signalType(address);
    const bool angle = isAngle(address);
    signal.title = address.toLower();
    switch (type) {
    case SignalType::Bool: signal.tooltip = QStringLiteral("Switch · sent as T / F"); break;
    case SignalType::Int: signal.tooltip = QStringLiteral("Integer · sent as i"); break;
    case SignalType::Float: signal.tooltip = QStringLiteral("Float · sent as f"); break;
    }
    if (angle) {
        const double limit = address.endsWith(QLatin1String("/pitch")) ? 90 : 180;
        signal.lo = -limit;
        signal.hi = limit;
    } else {
        signal.hi = type == SignalType::Int ? 2 : 1;
    }
    signal.sent = [type](double value) {
        if (type == SignalType::Bool) return value >= 0.5 ? 1.0 : 0.0;
        if (type == SignalType::Int) return std::round(value);
        return value;
    };
    signal.text = [type, angle](double value) { return signalText(type, angle, value); };
    signal.offered = filtersOffered(address);
    signal.invert = invertChain(address);
    return signal;
}
