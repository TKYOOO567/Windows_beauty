#include "platform/windows/dock/dock_desktop_layer.h"
#include "platform/windows/lume_window_ids.h"
#include "platform/windows/widget_ui/desktop_level.h"
#include <algorithm>
#include <cwchar>
#include <vector>

namespace lume::platform::windows {
namespace {
thread_local std::vector<DockDesktopLayer*> watchers;
bool OwnOverlay(HWND window) {
    // Our own glass and popup placements cannot feed the WinEvent watcher back.
    for (unsigned depth = 0; window && depth < 16; ++depth) {
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (pid != GetCurrentProcessId()) return false;
        if (desktop_level::IsDesktopWidget(window)) return true;
        wchar_t name[64]{};
        if (GetClassNameW(window, name, 64) && (wcscmp(name, lume::window_ids::LaunchpadClass) == 0 ||
            wcscmp(name, lume::window_ids::CollectionPopupClass) == 0)) return true;
        if (const HWND owner = desktop_level::SurfaceOwner(window)) window = owner;
        else window = GetWindow(window, GW_OWNER);
    }
    return false;
}
bool FullscreenProtected(HWND bar) {
    RECT area{};
    GetWindowRect(bar, &area);
    return window_layer::enabled &&
        (window_layer::balancedIdle || window_layer::Protected(area, window_layer::ReadContext()));
}
constexpr UINT Flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
HWND NextVisible(HWND window, HWND includeHidden = nullptr) {
    do {
        window = GetWindow(window, GW_HWNDNEXT);
    } while (window && window != includeHidden && !IsWindowVisible(window));
    return window;
}
}  // namespace

void DockDesktopLayer::Start(HWND icons, HWND bar) {
    Stop();
    icons_ = icons;
    bar_ = bar;
    watchers.push_back(this);
    constexpr DWORD ranges[][2]{{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
        {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
        {EVENT_OBJECT_DESTROY, EVENT_OBJECT_REORDER},
        {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
        {EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE}};
    for (std::size_t i = 0; i < hooks_.size(); ++i)
        hooks_[i] = SetWinEventHook(ranges[i][0], ranges[i][1], nullptr, Event, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (std::find(hooks_.begin(), hooks_.end(), nullptr) != hooks_.end())
        SetTimer(icons_, FallbackTimer, 1500, nullptr);
}
void DockDesktopLayer::Stop() {
    for (auto& hook : hooks_) { if (hook) UnhookWinEvent(hook); hook = nullptr; }
    if (icons_) KillTimer(icons_, FallbackTimer);
    watchers.erase(std::remove(watchers.begin(), watchers.end(), this), watchers.end());
    icons_ = bar_ = nullptr;
    pending_ = summoned_ = false;
}
void DockDesktopLayer::Request() {
    if (!pending_ && icons_) pending_ = PostMessageW(icons_, Message, 0, 0) != FALSE;
}
void CALLBACK DockDesktopLayer::Event(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object,
                                      LONG child, DWORD, DWORD) {
    if (event >= EVENT_OBJECT_CREATE) {
        if (object != OBJID_WINDOW || child != CHILDID_SELF) return;
        if (IsWindow(window) && window != GetDesktopWindow() && GetAncestor(window, GA_ROOT) != window) return;
        if (event == EVENT_OBJECT_LOCATIONCHANGE &&
            !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST)) return;
        if (OwnOverlay(window)) return;
    } else if (event == EVENT_SYSTEM_FOREGROUND && window && OwnOverlay(window)) {
        return;
    }
    for (auto* watcher : watchers)
        if (std::find(watcher->hooks_.begin(), watcher->hooks_.end(), hook) != watcher->hooks_.end())
            watcher->Request();
}
bool DockDesktopLayer::Place() {
    if (!icons_ || !bar_) return false;
    for (const HWND window : {icons_, bar_}) {
        if (IsIconic(window)) ShowWindow(window, SW_SHOWNOACTIVATE);
    }
    const bool raise = NextVisible(icons_, bar_) != bar_ || desktop_level::NeedsTopmostPlacement(icons_) ||
        desktop_level::NeedsTopmostPlacement(bar_);
    if (raise) {
        desktop_level::PlacementScope placement(icons_, bar_);
        // Relative insertion after the final topmost HWND can keep a window
        // demoted. Promote any affected layer while it is hidden, then place it.
        for (const HWND window : {icons_, bar_}) {
            if (!desktop_level::IsTopmost(window) &&
                !SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, Flags | SWP_HIDEWINDOW)) return false;
        }
        const HWND anchor = desktop_level::TopmostInsertAfter(icons_, bar_);
        // Keep both render layers in the same topmost band. Their owners and
        // existing input capture stay unchanged while an application is raised.
        HDWP pair = BeginDeferWindowPos(2);
        if (pair) pair = DeferWindowPos(pair, icons_, anchor, 0, 0, 0, 0, Flags | SWP_SHOWWINDOW);
        if (pair) pair = DeferWindowPos(pair, bar_, icons_, 0, 0, 0, 0, Flags | SWP_SHOWWINDOW);
        if (!pair || !EndDeferWindowPos(pair)) {
            if (!SetWindowPos(icons_, anchor, 0, 0, 0, 0, Flags | SWP_SHOWWINDOW) ||
                !SetWindowPos(bar_, icons_, 0, 0, 0, 0, Flags | SWP_SHOWWINDOW)) return false;
        }
    } else {
        for (const HWND window : {icons_, bar_}) {
            if (!IsWindowVisible(window) &&
                !SetWindowPos(window, nullptr, 0, 0, 0, 0, Flags | SWP_NOZORDER | SWP_SHOWWINDOW)) return false;
        }
    }
    const HWND below = NextVisible(bar_);
    if (desktop_level::SurfaceOwner(below) != bar_ || !desktop_level::IsTopmost(below))
        desktop_level::KeepOwnedGlassBelow(bar_);
    return desktop_level::IsTopmost(icons_) && desktop_level::IsTopmost(bar_) &&
        IsWindowVisible(icons_) && IsWindowVisible(bar_) && NextVisible(icons_) == bar_;
}
bool DockDesktopLayer::Summon(bool allowFullscreen) {
    if (!icons_ || !bar_ || (!allowFullscreen && FullscreenProtected(bar_)) || !Place()) return false;
    summoned_ = true;
    return true;
}
void DockDesktopLayer::Restore() {
    summoned_ = false;
    Place();
}
}  // namespace lume::platform::windows
