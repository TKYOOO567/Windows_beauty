#pragma once
#include "core/dock/dock_model.h"
#include "platform/windows/display_monitors.h"
#include <cstddef>
#include <optional>
#include <vector>

namespace lume::platform::windows {
class DockSummonEdge {
public:
    void Reset(std::optional<POINT> point, const std::vector<DisplayMonitor>& screens, dock::Edge edge) {
        touching_ = !point || Near(*point, screens, edge).has_value();
    }

    std::optional<std::size_t> Move(POINT point, const std::vector<DisplayMonitor>& screens, dock::Edge edge) {
        const auto target = Near(point, screens, edge);
        const bool entered = target.has_value() && !touching_;
        touching_ = target.has_value();
        return entered ? target : std::nullopt;
    }

    static std::optional<std::size_t> Near(POINT point, const std::vector<DisplayMonitor>& screens, dock::Edge edge, LONG strip = 1) {
        for (std::size_t slot = 0; slot < screens.size(); ++slot) {
            const auto& bounds = screens[slot].bounds;
            if (!PtInRect(&bounds, point)) continue;
            switch (edge) {
            case dock::Edge::Bottom:
                if (bounds.bottom - point.y <= strip) return slot;
                break;
            case dock::Edge::Top:
                if (point.y - bounds.top < strip) return slot;
                break;
            case dock::Edge::Left:
                if (point.x - bounds.left < strip) return slot;
                break;
            case dock::Edge::Right:
                if (bounds.right - point.x <= strip) return slot;
                break;
            }
        }
        return std::nullopt;
    }

private:
    bool touching_ = true;
};
}  // namespace lume::platform::windows
