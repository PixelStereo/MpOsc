#pragma once

#include "Signals.h"
#include <pxs/core/tree/model.h>

// Both surfaces publish tracking samples through the same tree. The desktop
// registers signals before the first frame so it can also mount row controls.
class TrackingPublisher {
    QMap<QString, bool> states;

public:
    TrackingPublisher() = default;
    TrackingPublisher(const TrackingPublisher &) = delete;
    TrackingPublisher &operator=(const TrackingPublisher &) = delete;

    // Destroy the tree and its getters before the state they reference.
    pxs::core::tree::Tree tree;

    bool declare(const QString &address)
    {
        const auto path = address.toStdString();
        if (tree.find(path)) return false;
        const auto type = signalType(address);
        if (type == SignalType::Bool) {
            auto &node = tree.add(path);
            node.type = "T";
            node.access = 1;
            node.description = "Current tracking state";
            node.get = [this, address] { return pxs::core::ValueList{states.value(address)}; };
        } else {
            tree.addSignal(path, signalTypeTag(type).toStdString(), "A tracking signal MpOsc sends to its destinations");
        }
        return true;
    }

    void publish(const QString &address, double value)
    {
        const auto type = signalType(address);
        if (type == SignalType::Bool) {
            const bool on = value != 0;
            const auto previous = states.constFind(address);
            if (previous != states.cend() && previous.value() == on) return;
            states.insert(address, on);
            tree.changed(address.toStdString());
        } else {
            using pxs::core::Value;
            tree.fire(address.toStdString(), {type == SignalType::Int ? Value(int(value)) : Value(float(value))});
        }
    }

    void publishFrame(const QJsonObject &result)
    {
        const auto values = signalsFor(result);
        auto update = tree.beginUpdate();
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            declare(it.key());
            publish(it.key(), it.value());
        }
    }
};
