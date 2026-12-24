#pragma once

#include <windows.h>
#include <shellapi.h>
#include <functional>
#include <iterator>
#include <juce_core/juce_core.h>

// Own the Windows notification icon directly so Windows can use the icon
// resource's small sizes and alpha masks without a bitmap conversion.
class WindowsTrayIcon
{
public:
    std::function<void()> onLeftClick, onRightClick;
    std::function<void(int)> onHotkey;

    WindowsTrayIcon ()
    {
        const auto instance = GetModuleHandleW (nullptr);
        taskbarCreated = RegisterWindowMessageW (L"TaskbarCreated");
        WNDCLASSW cls {};
        cls.lpfnWndProc = windowProc;
        cls.hInstance = instance;
        cls.lpszClassName = L"TurdPolishTrayWindow";
        RegisterClassW (&cls);
        window = CreateWindowExW (0, cls.lpszClassName, L"TurdPolish", WS_OVERLAPPED,
                                  0, 0, 0, 0, nullptr, nullptr, instance, this);
        // JUCE embeds this named icon group when ICON_BIG is set in CMake.
        icon = static_cast<HICON> (LoadImageW (instance, L"IDI_ICON1", IMAGE_ICON,
                                               GetSystemMetrics (SM_CXSMICON),
                                               GetSystemMetrics (SM_CYSMICON), LR_DEFAULTCOLOR));
        if (window != nullptr && icon != nullptr)
        {
            data.cbSize = sizeof (data);
            data.hWnd = window;
            data.uID = 1;
            data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
            data.uCallbackMessage = trayMessage;
            data.hIcon = icon;
            lstrcpynW (data.szTip, L"TurdPolish", (int) std::size (data.szTip));
            available = Shell_NotifyIconW (NIM_ADD, &data) != FALSE;
        }
    }

    virtual ~WindowsTrayIcon ()
    {
        if (available) Shell_NotifyIconW (NIM_DELETE, &data);
        if (window != nullptr) DestroyWindow (window);
        if (icon != nullptr) DestroyIcon (icon);
    }

    bool isAvailable () const { return available; }
    void focusForMenu () { if (window != nullptr) SetForegroundWindow (window); }
    void finishMenu () { if (window != nullptr) PostMessageW (window, WM_NULL, 0, 0); }

    bool registerHotkey (int id, UINT modifiers, UINT key)
    {
        return window != nullptr && RegisterHotKey (window, id, modifiers | MOD_NOREPEAT, key) != FALSE;
    }

    void unregisterHotkey (int id)
    {
        if (window != nullptr && id != 0) UnregisterHotKey (window, id);
    }

    void showInfoBubble (const juce::String& title, const juce::String& content)
    {
        if (! available) return;
        data.uFlags = NIF_INFO;
        lstrcpynW (data.szInfoTitle, title.toWideCharPointer (), (int) std::size (data.szInfoTitle));
        lstrcpynW (data.szInfo, content.toWideCharPointer (), (int) std::size (data.szInfo));
        data.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIconW (NIM_MODIFY, &data);
    }

private:
    static LRESULT CALLBACK windowProc (HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<WindowsTrayIcon*> (GetWindowLongPtrW (hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            self = static_cast<WindowsTrayIcon*> (reinterpret_cast<CREATESTRUCTW*> (lParam)->lpCreateParams);
            SetWindowLongPtrW (hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (self));
        }
        if (self != nullptr && message == trayMessage)
        {
            if (lParam == WM_LBUTTONUP && self->onLeftClick) self->onLeftClick();
            if (lParam == WM_RBUTTONUP && self->onRightClick) self->onRightClick();
            return 0;
        }
        if (self != nullptr && message == WM_HOTKEY && self->onHotkey)
        {
            self->onHotkey ((int) wParam);
            return 0;
        }
        if (self != nullptr && self->taskbarCreated != 0 && message == self->taskbarCreated)
        {
            if (self->icon != nullptr)
            {
                self->data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
                self->available = Shell_NotifyIconW (NIM_ADD, &self->data) != FALSE;
            }
            return 0;
        }
        return DefWindowProcW (hwnd, message, wParam, lParam);
    }

    static constexpr UINT trayMessage = WM_APP + 37;
    UINT taskbarCreated = 0;
    HWND window = nullptr;
    HICON icon = nullptr;
    NOTIFYICONDATAW data {};
    bool available = false;
};
