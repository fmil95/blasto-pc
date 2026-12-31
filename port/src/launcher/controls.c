/*
 * controls.c: the launcher's windows for the controls. A row for each action,
 * with two boxes for what does it: click one and press the new key or button.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include <string.h>

#include "../psx/binds.h"
#include "controls.h"

enum
{
    ID_SLOT = 1000, /* + action, slot */
    ID_CONTROLLER = 2000,
    ID_DEFAULTS,
    ID_INVERT
};
#define SLOT_COUNT  (ACTIONS * SLOTS)
#define CONTROLLERS 4

static struct
{
    HWND window, slot[SLOT_COUNT], controller, invert;
    Binds binds;
    const char *ini;
    HFONT font;
    int dpi, device, done;
    int waiting;      /* the box that waits for a key, or -1 */
    unsigned before;  /* what the controllers had pressed at the last look */
    int connected;    /* bit n: controller n + 1 */
} c;

static int scale(int v)
{
    return MulDiv(v, c.dpi, 96);
}

static unsigned short *bind_of(int slot)
{
    return &c.binds.in[c.device][slot / SLOTS][slot % SLOTS];
}

static void show_slot(int slot)
{
    char name[32];

    binds_name(c.device, *bind_of(slot), name, sizeof(name));
    SetWindowTextA(c.slot[slot], slot == c.waiting ? "Press..." : name);
}

static void show_all(void)
{
    int i;

    for (i = 0; i < SLOT_COUNT; i++)
    {
        show_slot(i);
    }
    if (c.device == DEV_JOY)
    {
        SendMessageA(c.controller, CB_SETCURSEL, c.binds.controller, 0);
    }
    if (c.invert != NULL)
    {
        SendMessageA(c.invert, BM_SETCHECK, c.binds.invert_mouse ? BST_CHECKED : BST_UNCHECKED, 0);
    }
}

static void wait_for(int slot)
{
    int was = c.waiting;

    c.waiting = slot;
    if (was >= 0)
    {
        show_slot(was);
    }
    if (slot >= 0)
    {
        show_slot(slot);
    }
}

/* Gives the waiting box its input, and takes it from any other. */
static void assign(int input)
{
    int i, slot = c.waiting;

    for (i = 0; i < SLOT_COUNT; i++)
    {
        if (*bind_of(i) == input && i != slot)
        {
            *bind_of(i) = 0;
            show_slot(i);
        }
    }
    *bind_of(slot) = (unsigned short)input;
    wait_for(-1);
}

/* ---- controllers -------------------------------------------------------------- */

static void list_controllers(void)
{
    int i;

    SendMessageA(c.controller, CB_RESETCONTENT, 0, 0);
    SendMessageA(c.controller, CB_ADDSTRING, 0, (LPARAM) "None");
    for (i = 0; i < CONTROLLERS; i++)
    {
        char text[48];

        snprintf(text, sizeof(text), "Controller %d%s", i + 1, c.connected >> i & 1 ? " (connected)" : "");
        SendMessageA(c.controller, CB_ADDSTRING, 0, (LPARAM)text);
    }
    SendMessageA(c.controller, CB_SETCURSEL, c.binds.controller, 0);
}

/* Any controller can press the new button, whichever is chosen. */
static void look_at_controllers(void)
{
    static int turn; /* asking for a missing controller is slow */
    unsigned now = 0;
    int i, connected = 0;

    turn++;
    for (i = 0; i < CONTROLLERS; i++)
    {
        XINPUT_STATE s;

        if (!(c.connected >> i & 1) && turn % 32 != i * 8 && turn != 1)
        {
            continue;
        }
        if (XInputGetState(i, &s) == ERROR_SUCCESS)
        {
            connected |= 1 << i;
            now |= binds_joystick(&s);
        }
    }
    if (connected != c.connected && !SendMessageA(c.controller, CB_GETDROPPEDSTATE, 0, 0))
    {
        c.connected = connected;
        list_controllers();
    }
    if (c.waiting >= 0 && (now & ~c.before))
    {
        for (i = 1; !((now & ~c.before) >> i & 1); i++)
        {
        }
        assign(i);
    }
    c.before = now;
}

/* ---- keyboard and mouse --------------------------------------------------------- */

/* The key or mouse button of a message, 0 for one that is none, -1 for Escape. */
static int pressed_in(const MSG *m)
{
    switch (m->message)
    {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            switch (m->wParam)
            {
                case VK_ESCAPE:
                    return -1;
                case VK_SHIFT:
                    return MapVirtualKeyA(m->lParam >> 16 & 0xFF, MAPVK_VSC_TO_VK_EX);
                case VK_CONTROL:
                    return m->lParam & (1 << 24) ? VK_RCONTROL : VK_LCONTROL;
                case VK_MENU: /* these are for Windows */
                case VK_LWIN:
                case VK_RWIN:
                case VK_APPS:
                case VK_F12: /* takes a screenshot */
                    return 0;
            }
            return (int)(m->wParam & 0xFF);
        case WM_LBUTTONDOWN:
            return VK_LBUTTON;
        case WM_RBUTTONDOWN:
            return VK_RBUTTON;
        case WM_MBUTTONDOWN:
            return VK_MBUTTON;
        case WM_XBUTTONDOWN:
            return HIWORD(m->wParam) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
        case WM_MOUSEWHEEL:
            return (short)HIWORD(m->wParam) > 0 ? KEY_WHEEL_UP : KEY_WHEEL_DOWN;
    }
    return 0;
}

/* What a box waits for, and the ways to empty one. 1 if the message was for that. */
static int take_message(const MSG *m)
{
    int i;

    if (c.waiting >= 0)
    {
        int input = pressed_in(m);

        if (input < 0)
        {
            wait_for(-1);
            return 1;
        }
        if (c.device == DEV_KEYS && input > 0)
        {
            assign(input);
            return 1;
        }
        /* the box's own double click, and every other key */
        return (c.device == DEV_KEYS && m->message == WM_LBUTTONDBLCLK) ||
               (m->message >= WM_KEYFIRST && m->message <= WM_KEYLAST);
    }
    if (m->message == WM_RBUTTONDOWN || (m->message == WM_KEYDOWN && m->wParam == VK_DELETE))
    {
        for (i = 0; i < SLOT_COUNT; i++)
        {
            if (m->hwnd == c.slot[i])
            {
                *bind_of(i) = 0;
                show_slot(i);
                return 1;
            }
        }
    }
    return 0;
}

/* ---- the window ------------------------------------------------------------------ */

static LRESULT CALLBACK controls_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int id = LOWORD(wp);

    switch (msg)
    {
        case WM_TIMER:
            look_at_controllers();
            return 0;
        case WM_COMMAND:
            if (id >= ID_SLOT && id < ID_SLOT + SLOT_COUNT)
            {
                if (HIWORD(wp) == BN_CLICKED)
                {
                    wait_for(id - ID_SLOT);
                }
                return 0;
            }
            switch (id)
            {
                case ID_CONTROLLER:
                    if (HIWORD(wp) == CBN_SELCHANGE)
                    {
                        c.binds.controller = (int)SendMessageA(c.controller, CB_GETCURSEL, 0, 0);
                    }
                    return 0;
                case ID_DEFAULTS:
                    wait_for(-1);
                    binds_default(&c.binds, c.device);
                    show_all();
                    return 0;
                case ID_INVERT:
                    c.binds.invert_mouse = SendMessageA(c.invert, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    return 0;
                case IDOK:
                    if (!binds_save(&c.binds, c.ini))
                    {
                        MessageBoxA(hwnd, "Could not write blasto.ini.", "Controls", MB_ICONERROR | MB_OK);
                        return 0;
                    }
                    c.done = 1;
                    return 0;
                case IDCANCEL:
                    c.done = 1;
                    return 0;
            }
            return 0;
        case WM_CLOSE:
            c.done = 1;
            return 0;
        case WM_CTLCOLORSTATIC:
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static HWND add(const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id)
{
    HWND r = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, scale(x), scale(y), scale(w), scale(h), c.window,
                             (HMENU)(INT_PTR)id, GetModuleHandleA(NULL), NULL);

    SendMessageA(r, WM_SETFONT, (WPARAM)c.font, TRUE);
    return r;
}

#define WIDTH   384
#define SLOT_W  96
#define ROW     24
#define BOX_X   168
#define LABEL_X 24
#define LABEL_W 140

static int add_controls(void)
{
    int a, s, y = 10, extra = c.device == DEV_KEYS ? 26 : 0;

    add("STATIC", c.device == DEV_KEYS ? "Click a box, then press a key or mouse button to bind."
                                      : "Click a box, then press a button or move a stick to bind.",
        SS_LEFT, 16, y, WIDTH - 32, 18, 0);
    add("STATIC", "Right-click a box to empty it, press Escape to unselect it.", SS_LEFT, 16, y + 18, WIDTH - 32, 18, 0);
    y += 44;
    if (c.device == DEV_JOY)
    {
        add("STATIC", "Controller", SS_LEFT, LABEL_X, y + 4, LABEL_W, 18, 0);
        c.controller = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, BOX_X, y, SLOT_W * 2 + 4, 200, ID_CONTROLLER);
        y += 32;
    }
    add("BUTTON", "Controls", BS_GROUPBOX, 12, y, WIDTH - 24, 20 + ACTIONS * ROW + extra + 6, 0);
    y += 20;
    for (a = 0; a < ACTIONS; a++)
    {
        add("STATIC", binds_action(a), SS_LEFT, LABEL_X, y + 3, LABEL_W, 18, 0);
        for (s = 0; s < SLOTS; s++)
        {
            c.slot[a * SLOTS + s] = add("BUTTON", "", BS_PUSHBUTTON | WS_TABSTOP, BOX_X + s * (SLOT_W + 4), y, SLOT_W, ROW - 1,
                                        ID_SLOT + a * SLOTS + s);
        }
        y += ROW;
    }
    if (c.device == DEV_KEYS)
    {
        c.invert = add("BUTTON", "Invert mouse aiming", BS_AUTOCHECKBOX | WS_TABSTOP, LABEL_X, y + 4, 200, 20, ID_INVERT);
    }
    y += extra + 16;
    add("BUTTON", "Defaults", BS_PUSHBUTTON | WS_TABSTOP, 12, y, 90, 28, ID_DEFAULTS);
    add("BUTTON", "OK", BS_PUSHBUTTON | WS_TABSTOP, WIDTH - 200, y, 90, 28, IDOK);
    add("BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, WIDTH - 102, y, 90, 28, IDCANCEL);
    return y + 40;
}

void controls_window(HWND owner, int device, const char *ini_path, HFONT font, int dpi)
{
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    static int registered;
    MONITORINFO mi;
    RECT rc, over;
    MSG msg;
    int x, y, w, h, quit = 0;

    memset(&c, 0, sizeof(c));
    c.ini = ini_path;
    c.font = font;
    c.dpi = dpi;
    c.device = device;
    c.waiting = -1;
    binds_load(&c.binds, ini_path);
    if (!registered)
    {
        WNDCLASSA wc;

        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = controls_proc;
        wc.hInstance = GetModuleHandleA(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        wc.lpszClassName = "BlastoControls";
        registered = RegisterClassA(&wc) != 0;
    }
    c.window = CreateWindowExA(WS_EX_DLGMODALFRAME, "BlastoControls", device == DEV_KEYS ? "Keyboard and Mouse" : "Joystick",
                               style, 0, 0, 100, 100, owner, NULL, GetModuleHandleA(NULL), NULL);
    if (c.window == NULL)
    {
        return;
    }
    SetRect(&rc, 0, 0, scale(WIDTH), scale(add_controls()));
    AdjustWindowRectEx(&rc, style, FALSE, WS_EX_DLGMODALFRAME);
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;
    /* over the launcher's middle, and all of it on the screen */
    GetWindowRect(owner, &over);
    mi.cbSize = sizeof(mi);
    GetMonitorInfoA(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi);
    x = (over.left + over.right - w) / 2;
    y = (over.top + over.bottom - h) / 2;
    x = max(mi.rcWork.left, min(x, mi.rcWork.right - w));
    y = max(mi.rcWork.top, min(y, mi.rcWork.bottom - h));
    SetWindowPos(c.window, NULL, x, y, w, h, SWP_NOZORDER);
    if (device == DEV_JOY)
    {
        list_controllers();
        look_at_controllers();
        SetTimer(c.window, 1, 30, NULL);
    }
    show_all();
    EnableWindow(owner, FALSE);
    ShowWindow(c.window, SW_SHOW);
    while (!c.done)
    {
        if (GetMessageA(&msg, NULL, 0, 0) <= 0)
        {
            quit = 1;
            break;
        }
        if (!take_message(&msg) && !IsDialogMessageA(c.window, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    EnableWindow(owner, TRUE); /* before this one goes, or another program comes to the front */
    DestroyWindow(c.window);
    SetForegroundWindow(owner);
    if (quit)
    {
        PostQuitMessage((int)msg.wParam);
    }
}
