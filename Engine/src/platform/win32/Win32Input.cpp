#include "Win32Internal.hpp"
#ifdef _WIN32
#include <Xinput.h>
#include <iterator>
#endif

namespace engine::platform::win32 {

#ifdef _WIN32

void Win32Input::BeginFrame()
{
    StandardInput::BeginFrame();
    m_padButtons = 0u;
    ++m_frame;
    if (!m_hwnd || GetForegroundWindow() != m_hwnd)
        return;
    static const auto getState = [] {
        const HMODULE module = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return module ? reinterpret_cast<decltype(&XInputGetState)>(GetProcAddress(module, "XInputGetState")) : nullptr;
    }();
    if (!getState)
        return;
    XINPUT_STATE state{};
    for (DWORD pad = 0; pad < XUSER_MAX_COUNT; ++pad)
    {
        // Asking for a gamepad that is not there is slow: one of them per frame, now and then.
        if (!m_padConnected[pad] && m_frame % 128u != 1u + pad * 32u)
            continue;
        m_padConnected[pad] = getState(pad, &state) == ERROR_SUCCESS;
        if (m_padConnected[pad])
            m_padButtons |= state.Gamepad.wButtons;
    }
}

bool Win32Input::GamepadDown(GamepadButton button) const
{
    constexpr WORD buttons[] = {0, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START,
        XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_RIGHT,
        XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT};
    const auto index = static_cast<size_t>(button);
    return index < std::size(buttons) && (m_padButtons & buttons[index]) != 0;
}


void Win32Input::SetCursorMode(bool captured, bool hidden)
{
    if (!m_hwnd || GetForegroundWindow() != m_hwnd || IsIconic(m_hwnd))
        captured = hidden = false;
    if (captured != m_captured)
    {
        // Relative packets keep turning at the edge and never include SetCursorPos.
        if (captured || m_rawMouse)
        {
            RAWINPUTDEVICE mouse{0x01, 0x02, captured ? 0u : RIDEV_REMOVE, captured ? m_hwnd : nullptr};
            const bool registered = RegisterRawInputDevices(&mouse, 1, sizeof(mouse)) != FALSE;
            m_rawMouse = captured && registered;
        }
        m_captured = captured;
    }
    // ShowCursor changes a counter. Balance each hide with exactly one show.
    if (hidden != m_hidden)
    {
        ShowCursor(hidden ? FALSE : TRUE);
        m_hidden = hidden;
    }
}

void Win32Input::CenterMouse(int32_t x, int32_t y)
{
    RECT client{};
    if (!m_hwnd || GetForegroundWindow() != m_hwnd || IsIconic(m_hwnd) ||
        !GetClientRect(m_hwnd, &client) || IsRectEmpty(&client))
        return;
    POINT point{x < 0 ? client.right / 2 : x, y < 0 ? client.bottom / 2 : y};
    if (!PtInRect(&client, point))
        return;
    POINT screen = point;
    if (!ClientToScreen(m_hwnd, &screen))
        return;
    POINT current{};
    if ((!GetCursorPos(&current) || current.x != screen.x || current.y != screen.y) &&
        !SetCursorPos(screen.x, screen.y))
        return;
    m_lastX = point.x;
    m_lastY = point.y;
    SyncMousePosition(m_lastX, m_lastY);
}

void Win32Input::PostRawMouse(HRAWINPUT handle)
{
    if (!m_rawMouse)
        return;
    RAWINPUT packet{};
    UINT size = sizeof(packet);
    if (GetRawInputData(handle, RID_INPUT, &packet, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
        packet.header.dwType != RIM_TYPEMOUSE)
        return;
    const auto& mouse = packet.data.mouse;
    if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
        OnMouseMoveEvent({m_lastX, m_lastY, mouse.lLastX, mouse.lLastY});
}

MousePosition Win32Input::GetMousePosition() const
{
    if (!m_hwnd)
        return StandardInput::GetMousePosition();
    POINT p{};
    GetCursorPos(&p);
    ScreenToClient(m_hwnd, &p);
    return MousePosition{static_cast<double>(p.x), static_cast<double>(p.y)};
}

bool Win32Input::PollEvent(InputEvent& out)
{
    std::scoped_lock lock(m_mutex);
    if (m_queue.empty()) {
        out = {};
        return false;
    }
    out = m_queue.front();
    m_queue.pop();
    return true;
}

void Win32Input::PostKeyEvent(Key key, bool pressed, bool repeat)
{
    if (key == Key::Unknown)
        return;
    InputKeyEvent e{key, pressed, repeat};
    OnKeyEvent(e);
    std::scoped_lock lock(m_mutex);
    InputEvent ev{};
    ev.type = InputEventType::Key;
    ev.key = e;
    m_queue.push(ev);
}

void Win32Input::PostCharacter(wchar_t unit)
{
    const auto value = static_cast<uint32_t>(unit);
    if (value >= 0xD800u && value <= 0xDBFFu)
    {
        m_highSurrogate = unit;
        return;
    }
    uint32_t codepoint = value;
    if (value >= 0xDC00u && value <= 0xDFFFu)
    {
        if (m_highSurrogate == 0)
            return;
        codepoint = 0x10000u + ((static_cast<uint32_t>(m_highSurrogate) - 0xD800u) << 10u) + (value - 0xDC00u);
    }
    m_highSurrogate = 0;
    OnCharacter(codepoint);
}

std::string Win32Input::ClipboardText() const
{
    std::string out;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(m_hwnd))
        return out;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT))
    {
        if (const auto* wide = static_cast<const wchar_t*>(GlobalLock(data)))
        {
            const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
            if (bytes > 1)
            {
                out.resize(static_cast<size_t>(bytes));
                WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), bytes, nullptr, nullptr);
                out.pop_back();   // the terminating zero
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return out;
}

void Win32Input::SetClipboardText(std::string_view utf8) const
{
    const int units = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (units < 0 || !OpenClipboard(m_hwnd))
        return;
    EmptyClipboard();
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(units) + 1u) * sizeof(wchar_t)))
    {
        if (auto* wide = static_cast<wchar_t*>(GlobalLock(memory)))
        {
            if (units > 0)
                MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide, units);
            wide[units] = L'\0';
            GlobalUnlock(memory);
            if (!SetClipboardData(CF_UNICODETEXT, memory))
                GlobalFree(memory);
        }
        else
            GlobalFree(memory);
    }
    CloseClipboard();
}

void Win32Input::PostMouseMove(int32_t x, int32_t y)
{
    InputMouseMoveEvent e{x, y, m_rawMouse ? 0 : x - m_lastX, m_rawMouse ? 0 : y - m_lastY};
    m_lastX = x;
    m_lastY = y;
    OnMouseMoveEvent(e);
    std::scoped_lock lock(m_mutex);
    InputEvent ev{};
    ev.type = InputEventType::MouseMove;
    ev.mouseMove = e;
    m_queue.push(ev);
}

void Win32Input::PostMouseButton(MouseButton btn, bool pressed, int32_t x, int32_t y)
{
    InputMouseButtonEvent e{btn, pressed, x, y};
    OnMouseButtonEvent(e);
    std::scoped_lock lock(m_mutex);
    InputEvent ev{};
    ev.type = InputEventType::MouseButton;
    ev.mouseButton = e;
    m_queue.push(ev);
}

void Win32Input::PostMouseScroll(float delta)
{
    InputMouseScrollEvent e{delta};
    OnMouseScrollEvent(e);
    std::scoped_lock lock(m_mutex);
    InputEvent ev{};
    ev.type = InputEventType::MouseScroll;
    ev.mouseScroll = e;
    m_queue.push(ev);
}

#endif

} // namespace engine::platform::win32
