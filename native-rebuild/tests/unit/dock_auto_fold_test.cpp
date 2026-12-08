#include "apps/shell/dock_session.h"
#include "platform/windows/dock/dock_window.h"
#include "platform/windows/lume_window_ids.h"
#include "platform/windows/widget_ui/desktop_level.h"
#include <objbase.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace lume::platform::windows;
namespace {
void Check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s (Win32=%lu)\n", message, GetLastError());
    std::exit(1);
}
void Pump(DWORD milliseconds) {
    const auto end = GetTickCount64() + milliseconds;
    do {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    } while (GetTickCount64() < end);
}
template<class Predicate> bool WaitFor(Predicate condition, DWORD timeout = 1500) {
    const auto end = GetTickCount64() + timeout;
    while (!condition() && GetTickCount64() < end) Pump(10);
    return condition();
}
HWND FixtureWindow(const wchar_t* name, const RECT& area, DWORD style = WS_POPUP, HWND parent = nullptr) {
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = name;
    Check(RegisterClassW(&windowClass) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS, "register fixture window class");
    const auto window = CreateWindowExW(WS_EX_NOACTIVATE, name, name, style,
        area.left, area.top, area.right - area.left, area.bottom - area.top,
        parent, nullptr, windowClass.hInstance, nullptr);
    Check(window != nullptr, "create fixture window");
    ShowWindow(window, SW_SHOWNOACTIVATE);
    return window;
}
bool Layers(HWND icons, HWND bar, bool shown) {
    return IsWindow(icons) && IsWindow(bar) &&
        (IsWindowVisible(icons) != FALSE) == shown && (IsWindowVisible(bar) != FALSE) == shown;
}
void WindowScenario(HWND app) {
    unsigned activated = 0;
    DockWindowPorts ports;
    ports.publishSlots = false;
    ports.activate = [&](std::size_t item) {
        Check(item == 0, "revealed Dock hit reaches the same displayed item");
        ++activated;
    };
    DockWindow dock(GetModuleHandleW(nullptr), std::move(ports));
    DockAppearance look;
    look.transparent = true;
    const std::vector<lume::dock::Item> items{{lume::dock::Kind::Launchpad, "fixture", "Fixture"}};
    Check(dock.Show(items, look) && dock.Revealed(), "native Dock initially reveals normally");
    const auto icons = dock.Handle(), bar = dock.BarHandle();
    Check(Layers(icons, bar, true), "both real layers start visible");
    const RECT resting = dock.ScreenBounds();
    Check(!IsRectEmpty(&resting), "record resting screen geometry");
    const HWND foreground = GetForegroundWindow();
    dock.SetRevealed(false);
    Check(!dock.Revealed() && dock.Visible(), "fold changes presentation while Dock remains enabled");
    SendMessageW(icons, WM_CANCELMODE, 0, 0);
    Check(WaitFor([&] { return Layers(icons, bar, false); }), "input cancellation cannot interrupt folding");
    const RECT folded = dock.ScreenBounds();
    Check(EqualRect(&folded, &resting), "a folded Dock retains resting geometry for edge recovery");
    Check(!dock.DragHover({(resting.left + resting.right) / 2, (resting.top + resting.bottom) / 2}),
        "an invisible Dock does not claim an external drag over its former position");
    Check(dock.Show(items, look) && Layers(icons, bar, false), "program and style refresh cannot unfold hidden layers");
    dock.RefreshDesktopLayer();
    Check(Layers(icons, bar, false), "normal Z-order repair cannot unfold hidden layers");
    dock.SetRevealed(true);
    Check(WaitFor([&] { return Layers(icons, bar, true) && !dock.Animating(); }), "reveal restores the same native pair");
    const RECT revealed = dock.ScreenBounds();
    Check(EqualRect(&revealed, &resting), "reveal uses the original resting geometry");
    Check(desktop_level::Above(icons, bar) && desktop_level::Above(bar, app), "revealed layers respect Dock and application order");
    for (const HWND layer : {icons, bar}) {
        constexpr LONG_PTR expected = WS_EX_TOPMOST | WS_EX_NOACTIVATE;
        Check((GetWindowLongPtrW(layer, GWL_EXSTYLE) & expected) == expected, "reveal keeps topmost and no-activate styles");
    }
    const RECT icon = dock.IconBounds(0);
    POINT point{(icon.left + icon.right) / 2, (icon.top + icon.bottom) / 2};
    Check(!IsRectEmpty(&icon) && ScreenToClient(icons, &point), "find interactive icon after reveal");
    const LPARAM hit = MAKELPARAM(point.x, point.y);
    Check(SendMessageW(icons, WM_MOUSEACTIVATE, reinterpret_cast<WPARAM>(app), MAKELPARAM(HTCLIENT,WM_LBUTTONDOWN)) == MA_NOACTIVATE,
        "Dock acknowledges mouse activation without taking focus");
    SendMessageW(icons, WM_LBUTTONDOWN, MK_LBUTTON, hit);
    SendMessageW(icons, WM_LBUTTONUP, 0, hit);
    Check(activated == 1 && GetForegroundWindow() == foreground, "a revealed icon is clickable without changing foreground");
    dock.SetRevealed(false);
    dock.SetRevealed(true);
    Check(WaitFor([&] { return Layers(icons, bar, true) && !dock.Animating(); }),
        "quick reversal settles with its final visible target");
    dock.Stop();
    Check(!IsWindow(icons) && !IsWindow(bar), "stopping releases both real layers");
}
struct Files final : lume::settings::IFileStore {
    std::map<std::string, std::string> values;
    bool Read(const std::string& path, std::string& out) const override {
        const auto found = values.find(path);
        if (found == values.end()) return false;
        out = found->second;
        return true;
    }
    bool Exists(const std::string& path) const override { return values.count(path) != 0; }
    bool Write(const std::string& path, const std::string& value) override { values[path] = value; return true; }
    bool Rename(const std::string& from, const std::string& to) override {
        auto entry = values.extract(from);
        if (entry.empty()) return false;
        values[to] = std::move(entry.mapped());
        return true;
    }
    bool Remove(const std::string& path) override { values.erase(path); return true; }
};
void SessionScenario(HWND app, const DisplayMonitor& monitor) {
    const HWND desktop = FixtureWindow(L"Progman", monitor.bounds);
    FixtureWindow(L"SHELLDLL_DefView", {0, 0, 1, 1}, WS_CHILD, desktop);
    Check(desktop_level::Host() == desktop, "the synthetic Explorer window is recognized as the desktop host");
    const HWND originalForeground = GetForegroundWindow();
    const auto middle = [](const RECT& bounds) {
        return POINT{bounds.left + (bounds.right - bounds.left) / 2,
            bounds.top + (bounds.bottom - bounds.top) / 2};
    };
    const POINT away = middle(monitor.bounds);
    POINT cursor = away;
    HWND foreground = desktop;
    std::vector<bool> taskbar;
    lume::shell::DockSessionOptions options;
    options.preferencesPath = "dock-fold.json";
    options.verification = true;
    options.monitors = [&] { return std::vector<DisplayMonitor>{monitor}; };
    options.foreground = [&] { return foreground; };
    options.cursor = [&] { return std::optional<POINT>{cursor}; };
    options.setTaskbarHidden = [&](bool hidden) { taskbar.push_back(hidden); return true; };
    Files files;
    lume::dock::Preferences preferences;
    preferences.enabled = true;
    preferences.transparent = true;
    preferences.showRunning = preferences.showStartMenu = preferences.controlCenter = preferences.launchpadEnabled = false;
    preferences.bottomOffset = 28;
    Check(lume::dock::Encode(preferences, files.values[options.preferencesPath]), "seed isolated Dock profile");
    const auto savedProfile = files.values;
    lume::shell::DockSession session(GetModuleHandleW(nullptr), options, {}, {}, {}, [] { return false; }, &files);
    Check(session.Restore() && session.Running(), "restore Dock while the desktop has focus");
    const auto icons = session.Handle();
    const auto bar = FindWindowW(lume::window_ids::DockBarClass, nullptr);
    Check(GetWindowThreadProcessId(bar, nullptr) == GetCurrentThreadId(), "find the Dock bar on the test desktop");
    Check(WaitFor([&] { return Layers(icons, bar, true); }), "desktop keeps both layers visible away from the edge");
    RECT rest{};
    Check(GetWindowRect(bar, &rest) != FALSE && !IsRectEmpty(&rest), "read session Dock geometry while revealed");
    Check(taskbar == std::vector<bool>{true}, "enabling Dock requests taskbar hiding once");

    foreground = app;
    Check(WaitFor([&] { return Layers(icons, bar, false); }), "an ordinary foreground window folds the Dock");
    Check(session.Handle() == icons && session.Running(), "automatic fold keeps the same session and native window");
    cursor = {monitor.bounds.left + 12, monitor.bounds.bottom - 1};
    Check(WaitFor([&] { return Layers(icons, bar, true); }), "touching the bottom edge reveals both layers");
    cursor = middle(rest);
    Pump(850);
    Check(Layers(icons, bar, true) && desktop_level::Above(icons, bar) && desktop_level::Above(bar, app),
        "leaving the edge for the Dock holds the visible pair over the application");
    Check(GetForegroundWindow() == originalForeground, "the bottom-edge gesture never changes the foreground window");
    cursor = away;
    Pump(100);
    Check(Layers(icons, bar, true), "a brief departure gives the pointer time to return");
    cursor = middle(rest);
    Pump(500);
    Check(Layers(icons, bar, true), "returning before the leave delay cancels retraction");
    cursor = away;
    Check(WaitFor([&] { return Layers(icons, bar, false); }), "leaving the Dock retracts it while the application remains foreground");
    Check(taskbar == std::vector<bool>{true} && files.values == savedProfile,
        "temporary folding leaves the user's taskbar request and profile intact");

    cursor = {monitor.bounds.left + 12, monitor.bounds.bottom - 1};
    Check(WaitFor([&] { return Layers(icons, bar, true); }), "entering the edge again reveals the Dock");
    cursor = middle(rest);
    const auto anotherApp = FixtureWindow(L"LumeDockAutoFoldSecondApplication", monitor.work, WS_OVERLAPPEDWINDOW);
    foreground = anotherApp;
    Check(WaitFor([&] { return Layers(icons, bar, false); }),
        "switching applications retracts the Dock even with the pointer over its previous position");
    DestroyWindow(anotherApp);
    foreground = desktop;
    Check(WaitFor([&] { return Layers(icons, bar, true); }), "returning to desktop restores the same Dock with the pointer away");
    Check(session.Handle() == icons && GetForegroundWindow() == originalForeground, "desktop transition preserves HWND and foreground");
    session.Shutdown();
    Check(taskbar == std::vector<bool>{true, false} && !IsWindow(icons) && !IsWindow(bar),
        "shutdown releases the Dock and restores the previous taskbar request");
    DestroyWindow(desktop);
}
void Scenario() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "initialize isolated Dock COM apartment");
    const auto monitors = ConnectedDisplayMonitors();
    const auto primary = std::find_if(monitors.begin(), monitors.end(), [](const auto& monitor) { return monitor.primary; });
    Check(primary != monitors.end(), "read primary display geometry");
    RECT application = primary->work;
    InflateRect(&application, (application.left - application.right) / 8,
        (application.top - application.bottom) / 8);
    const HWND app = FixtureWindow(L"LumeDockAutoFoldTestApplication", application, WS_OVERLAPPEDWINDOW);
    WindowScenario(app);
    SessionScenario(app, *primary);
    DestroyWindow(app);
    CoUninitialize();
}
}  // namespace
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto deskName = L"LumeDockAutoFoldTest-" + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    Check(desktop != nullptr, "create isolated desktop without switching user input");
    std::thread run([&] {
        Check(SetThreadDesktop(desktop) != FALSE, "bind test thread to isolated desktop");
        Scenario();
    });
    run.join();
    Check(CloseDesktop(desktop) != FALSE, "release isolated desktop");
    std::puts("PASS Dock auto-fold visibility, input and foreground on an isolated desktop");
}
