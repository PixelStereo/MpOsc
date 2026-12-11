#pragma once

#include <pxs/core/tree/parameter.h>
#include <pxs/core/tree/tree.h>

#include <QByteArray>
#include <QSettings>
#include <QtMath>

#include <algorithm>
#include <memory>
#include <utility>

struct DetectionOptions {
    struct Field {
        const char *path;
        const char *settingsKey;
        const char *label;
        const char *description;
        int DetectionOptions::*member;
        int minimum, maximum, initial, decimals, scale;

        double publicValue(int stored) const { return double(stored) / scale; }
    };

    int confidence = 50;
    int tracking = 50;
    int hands = 2;

    inline static constexpr Field fields[] = {
        {"/detection/confidence", "video/minDetection", "Min detection",
         "Confidence needed to acquire a new subject", &DetectionOptions::confidence, 0, 100, 50, 2, 100},
        {"/detection/tracking", "video/minTracking", "Min tracking",
         "Confidence needed to keep tracking between frames", &DetectionOptions::tracking, 0, 100, 50, 2, 100},
        {"/detection/hands", "video/maxHands", "Max hands",
         "Maximum simultaneous hand detections", &DetectionOptions::hands, 1, 2, 2, 0, 1},
    };

    pxs::core::tree::Node &bind(pxs::core::tree::Tree &tree, const Field &field)
    {
        using pxs::core::Value;
        using pxs::core::tree::Parameter;
        const auto value = [this, field] {
            const int stored = this->*field.member;
            return field.decimals == 0 ? Value(stored) : Value(field.publicValue(stored));
        };
        auto parameter = std::make_unique<Parameter>(field.path, field.label,
            field.decimals == 0 ? Parameter::Type::Int : Parameter::Type::Float);
        // Keep OSCQuery's reset value at the setting loaded at startup.
        parameter->range(field.publicValue(field.minimum), field.publicValue(field.maximum))
            .step(field.publicValue(1)).byDefault(value()).bind(value, [this, field](const Value &v) {
                this->*field.member = qRound(v.number().value() * field.scale);
            });
        auto &node = tree.add(field.path, std::move(parameter));
        node.description = field.description;
        node.set = [this, &tree, field, set = std::move(node.set)](const pxs::core::ValueList &values) {
            const int before = this->*field.member;
            if (!set(values)) return false;
            if (this->*field.member != before) tree.changed(field.path);
            return true;
        };
        return node;
    }

    void load(const QSettings &settings, const pxs::core::tree::Tree &tree)
    {
        for (const auto &field : fields) {
            const int stored = std::clamp(settings.value(field.settingsKey, field.initial).toInt(),
                                          field.minimum, field.maximum);
            if (this->*field.member == stored) continue;
            this->*field.member = stored;
            tree.changed(field.path);
        }
    }

    void store(QSettings &settings) const
    {
        for (const auto &field : fields)
            settings.setValue(field.settingsKey, this->*field.member);
    }

    QByteArray packet() const
    {
        return QByteArray::number(confidence) + ' ' + QByteArray::number(tracking) + ' ' + QByteArray::number(hands);
    }
};
