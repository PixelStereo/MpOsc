#pragma once

#include <pxs/core/tree/bind.h>

// OSC, sliders, settings and worker packets share native MediaPipe thresholds.
struct DetectionOptions {
    float confidence = 0.5f, tracking = 0.5f;
    int hands = 2;

    static void describe(auto &b)
    {
        b.field("confidence", &DetectionOptions::confidence).range(0, 1).byDefault(0.5f).description =
            "Confidence needed to acquire a new subject";
        b.field("tracking", &DetectionOptions::tracking).range(0, 1).byDefault(0.5f).description =
            "Confidence needed to keep tracking between frames";
        b.field("hands", &DetectionOptions::hands).range(1, 2).byDefault(2).description = "Maximum simultaneous hand detections";
    }
};

// Route both control surfaces through the same setter. changed() sends UDP feedback and
// Tree::write detects the notification so a local observer receives it just once.
inline pxs::core::tree::Binding mountDetection(pxs::core::tree::Tree &tree, DetectionOptions &options)
{
    auto update = tree.beginUpdate();
    auto binding = pxs::core::tree::bind(tree, "/detection", options);
    if (!binding) return binding;
    for (const auto *path : {"/detection/confidence", "/detection/tracking", "/detection/hands"}) {
        auto &node = *tree.find(path);
        // Tree::reset already notifies observers. Keep its setter independent of OSC feedback.
        node.reset = [&node, set = node.set] { return set(node.defaultValue()); };
        node.set = [&tree, path = node.path(), get = node.get, set = std::move(node.set)](const auto &args) {
            const auto before = get();
            if (!set(args)) return false;
            if (get() != before) tree.changed(path);
            return true;
        };
    }
    return binding;
}
