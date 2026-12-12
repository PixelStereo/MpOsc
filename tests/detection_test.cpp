#include "DetectionOptions.h"
#include <pxs/core/tree/oscquery.h>
#include <cstdio>

int main()
{
    using namespace pxs::core;
    DetectionOptions first, second;
    tree::Tree desktop, service;
    auto a = mountDetection(desktop, first);
    auto b = mountDetection(service, second);
    if (!a || !b || tree::describeJson(desktop) != tree::describeJson(service)) return 1;
    for (const auto path : {"/detection/confidence", "/detection/tracking"}) {
        const auto *node = desktop.find(path);
        if (!node || node->type != "i" || node->get().front().number() != 50) return 9;
    }
    if (service.write("/detection/tracking", {1}) != tree::WriteResult::Changed || second.tracking != 1) return 10;
    service.write("/detection/tracking", {50});
    int seen = 0;
    desktop.addObserver([&](const auto &, const auto &) { ++seen; });
    if (desktop.write("/detection/confidence", {84}) != tree::WriteResult::Changed || seen != 1) return 2;
    if (desktop.write("/detection/confidence", {84}) != tree::WriteResult::Unchanged || seen != 1) return 3;
    if (service.apply(osc::Message{"/detection/confidence", "i", {84}}) != 1) return 4;
    if (first.confidence != 84 || second.confidence != first.confidence) return 5;
    if (tree::describeJson(desktop) != tree::describeJson(service)) return 6;
    if (!desktop.reset("/detection/confidence") || first.confidence != 50 || seen != 2) return 11;
    if (desktop.write("/detection/hands", {0}) != tree::WriteResult::Changed || first.hands != 1) return 7;
    desktop.setLocked("/detection/tracking", true);
    if (desktop.write("/detection/tracking", {1}) != tree::WriteResult::Rejected || first.tracking != 50) return 8;
    std::puts("detection: ok");
}
