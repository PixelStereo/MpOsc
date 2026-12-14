#include <pxs/core/osc/codec.h>
#include <pxs/core/oscquery/description.h>
#include "DetectionOptions.h"
#include <cstdio>

int main()
{
    using namespace pxs::core;
    DetectionOptions first, second;
    tree::Tree desktop, service;
    auto a = mountDetection(desktop, first);
    auto b = mountDetection(service, second);
    if (!a || !b || oscquery::describeJson(desktop) != oscquery::describeJson(service)) return 1;
    for (const auto path : {"/detection/confidence", "/detection/tracking"}) {
        const auto *node = desktop.find(path);
        if (!node || node->type != "f" || node->get().front().number() != 0.5f) return 9;
    }
    if (service.write("/detection/tracking", {1.f}) != tree::WriteResult::Changed || second.tracking != 1) return 10;
    service.write("/detection/tracking", {0.5f});
    int seen = 0;
    desktop.addObserver([&](const auto &, const auto &) { ++seen; });
    if (desktop.write("/detection/confidence", {0.8375f}) != tree::WriteResult::Changed || seen != 1) return 2;
    if (desktop.write("/detection/confidence", {0.8375f}) != tree::WriteResult::Unchanged || seen != 1) return 3;
    if (service.apply(osc::Message{"/detection/confidence", "f", {0.8375f}}) != 1) return 4;
    if (first.confidence != 0.8375f || second.confidence != first.confidence) return 5;
    if (oscquery::describeJson(desktop) != oscquery::describeJson(service)) return 6;
    if (!desktop.reset("/detection/confidence") || first.confidence != 0.5f || seen != 2) return 11;
    if (desktop.write("/detection/hands", {0}) != tree::WriteResult::Changed || first.hands != 1) return 7;
    desktop.setLocked("/detection/tracking", true);
    if (desktop.write("/detection/tracking", {1.f}) != tree::WriteResult::Rejected || first.tracking != 0.5f) return 8;
    std::puts("detection: ok");
}
