/*
 * binds.c: the controls in blasto.ini, for the game and for the launcher.
 *
 *   keys=up:W,Up;down:S,Down;...      keyboard and mouse
 *   joystick=up:D-Pad Up,L Stick Up;...  controller
 *   controller=1                      which controller, 0 for none
 *   mouse_invert=0                    (binds.h)
 *
 * Without a line, its default; what a line leaves out has
 * no key. A key without a name here is written as # and its code.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "binds.h"

#define LINE 2048
#define STICK 16000 /* how far a stick goes to count as pressed */

static const char *const action_keys[ACTIONS] = {"up", "down", "left", "right", "square", "cross", "circle", "triangle",
                                                 "l1", "r1", "l2", "r2", "start", "select"};
static const char *const action_names[ACTIONS] = {
    "Forward", "Back", "Turn Left", "Turn Right", "Shoot (Square)", "Jump (Cross)", "Special Weapon (Circle)",
    "Use (Triangle)", "Aim (L1)", "Walk (R1)", "Strafe Left (L2)", "Strafe Right (R2)", "Pause (Start)", "Map (Select)"};

static const struct
{
    int code;
    const char *name;
} key_names[] = {
    {VK_LBUTTON, "Left Mouse"}, {VK_RBUTTON, "Right Mouse"}, {VK_MBUTTON, "Middle Mouse"},
    {VK_XBUTTON1, "Mouse 4"}, {VK_XBUTTON2, "Mouse 5"}, {KEY_WHEEL_UP, "Wheel Up"}, {KEY_WHEEL_DOWN, "Wheel Down"},
    {VK_UP, "Up"}, {VK_DOWN, "Down"}, {VK_LEFT, "Left"}, {VK_RIGHT, "Right"},
    {VK_SPACE, "Space"}, {VK_RETURN, "Enter"}, {VK_BACK, "Backspace"}, {VK_TAB, "Tab"},
    {VK_LSHIFT, "Left Shift"}, {VK_RSHIFT, "Right Shift"}, {VK_LCONTROL, "Left Ctrl"}, {VK_RCONTROL, "Right Ctrl"},
    {VK_CAPITAL, "Caps Lock"}, {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_HOME, "Home"}, {VK_END, "End"},
    {VK_PRIOR, "Page Up"}, {VK_NEXT, "Page Down"}, {VK_PAUSE, "Pause"}, {VK_SCROLL, "Scroll Lock"}, {VK_NUMLOCK, "Num Lock"},
    {VK_NUMPAD0, "Num 0"}, {VK_NUMPAD1, "Num 1"}, {VK_NUMPAD2, "Num 2"}, {VK_NUMPAD3, "Num 3"}, {VK_NUMPAD4, "Num 4"},
    {VK_NUMPAD5, "Num 5"}, {VK_NUMPAD6, "Num 6"}, {VK_NUMPAD7, "Num 7"}, {VK_NUMPAD8, "Num 8"}, {VK_NUMPAD9, "Num 9"},
    {VK_MULTIPLY, "Num *"}, {VK_ADD, "Num +"}, {VK_SUBTRACT, "Num -"}, {VK_DECIMAL, "Num ."}, {VK_DIVIDE, "Num /"},
    {VK_CLEAR, "Num Clear"},
};
#define KEY_NAMES ((int)(sizeof(key_names) / sizeof(key_names[0])))

static const char *const joy_names[JOY_INPUTS] = {
    "", "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Back", "Start", "L Stick Press", "R Stick Press",
    "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right", "L Stick Up", "L Stick Down", "L Stick Left", "L Stick Right",
    "R Stick Up", "R Stick Down", "R Stick Left", "R Stick Right"};

static const unsigned short default_keys[ACTIONS][SLOTS] = {
    {'W', VK_UP}, {'S', VK_DOWN}, {'A', VK_LEFT}, {'D', VK_RIGHT},
    {VK_LBUTTON}, {VK_SPACE}, {VK_MBUTTON, 'X'}, {'E'},
    {VK_RBUTTON, 'Q'}, {VK_LCONTROL}, {VK_LSHIFT}, {VK_RSHIFT}, {VK_RETURN}, {'M'}};

/* the game knows no sticks: the left one is a D-pad */
static const unsigned short default_joy[ACTIONS][SLOTS] = {
    {JOY_UP, JOY_LS_UP}, {JOY_DOWN, JOY_LS_DOWN}, {JOY_LEFT, JOY_LS_LEFT}, {JOY_RIGHT, JOY_LS_RIGHT},
    {JOY_X}, {JOY_A}, {JOY_B}, {JOY_Y},
    {JOY_LB}, {JOY_RB}, {JOY_LT}, {JOY_RT}, {JOY_START}, {JOY_BACK}};

const char *binds_action(int action)
{
    return action_names[action];
}

/* The name in the file; for show, a key without one is what the player's keyboard has on it. */
static void input_name(int device, int input, int show, char *out, int size)
{
    int i;

    out[0] = 0;
    if (input == 0)
    {
        return;
    }
    if (device == DEV_JOY)
    {
        snprintf(out, size, "%s", input < JOY_INPUTS ? joy_names[input] : "");
        return;
    }
    for (i = 0; i < KEY_NAMES; i++)
    {
        if (key_names[i].code == input)
        {
            snprintf(out, size, "%s", key_names[i].name);
            return;
        }
    }
    if ((input >= 'A' && input <= 'Z') || (input >= '0' && input <= '9'))
    {
        snprintf(out, size, "%c", input);
    }
    else if (input >= VK_F1 && input <= VK_F24)
    {
        snprintf(out, size, "F%d", input - VK_F1 + 1);
    }
    else
    {
        WCHAR c = show ? (WCHAR)(MapVirtualKeyW(input, MAPVK_VK_TO_CHAR) & 0x7FFF) : 0;

        if (c <= ' ' || WideCharToMultiByte(CP_ACP, 0, &c, 1, out, size - 1, NULL, NULL) != 1)
        {
            snprintf(out, size, show ? "Key %d" : "#%d", input);
        }
        else
        {
            out[1] = 0;
        }
    }
}

void binds_name(int device, int input, char *out, int size)
{
    input_name(device, input, 1, out, size);
}

static int input_code(int device, const char *name)
{
    int i, n = device == DEV_JOY ? JOY_INPUTS : KEY_INPUTS;
    char s[32];

    if (name[0] == '#')
    {
        i = atoi(name + 1);
        return i > 0 && i < n ? i : 0;
    }
    for (i = 1; i < n; i++)
    {
        input_name(device, i, 0, s, sizeof(s));
        if (_stricmp(s, name) == 0)
        {
            return i;
        }
    }
    return 0;
}

void binds_default(Binds *b, int device)
{
    if (device == DEV_KEYS)
    {
        memcpy(b->in[device], default_keys, sizeof(default_keys));
        b->invert_mouse = 0;
        return;
    }
    memcpy(b->in[device], default_joy, sizeof(default_joy));
    b->controller = 1;
}

static void parse(unsigned short in[ACTIONS][SLOTS], int device, char *text)
{
    char *part, *next;

    memset(in, 0, sizeof(in[0]) * ACTIONS);
    for (part = text; part != NULL; part = next)
    {
        char *names;
        int a, slot = 0;

        next = strchr(part, ';');
        if (next != NULL)
        {
            *next++ = 0;
        }
        names = strchr(part, ':');
        if (names == NULL)
        {
            continue;
        }
        *names++ = 0;
        for (a = 0; a < ACTIONS && _stricmp(action_keys[a], part) != 0; a++)
        {
        }
        while (a < ACTIONS && names != NULL && slot < SLOTS)
        {
            char *comma = strchr(names, ',');

            if (comma != NULL)
            {
                *comma++ = 0;
            }
            in[a][slot] = (unsigned short)input_code(device, names);
            slot += in[a][slot] != 0;
            names = comma;
        }
    }
}

static const char *const line_keys[2] = {"keys", "joystick"};

void binds_load(Binds *b, const char *ini_path)
{
    char line[LINE];
    int d;
    FILE *f = fopen(ini_path, "r");

    binds_default(b, DEV_KEYS);
    binds_default(b, DEV_JOY);
    if (f == NULL)
    {
        return;
    }
    while (fgets(line, sizeof(line), f) != NULL)
    {
        char *value = strchr(line, '=');

        if (value == NULL)
        {
            continue;
        }
        *value++ = 0;
        value[strcspn(value, "\r\n")] = 0;
        for (d = 0; d < 2; d++)
        {
            if (strcmp(line, line_keys[d]) == 0)
            {
                parse(b->in[d], d, value);
            }
        }
        if (strcmp(line, "mouse_invert") == 0)
        {
            b->invert_mouse = atoi(value) != 0;
        }
        if (strcmp(line, "controller") == 0)
        {
            int n = atoi(value);

            b->controller = n >= 0 && n <= 4 ? n : 0;
        }
    }
    fclose(f);
}

static int is_ours(const char *line)
{
    static const char *const keys[] = {"keys=", "joystick=", "controller=", "mouse_invert="};
    int i;

    for (i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); i++)
    {
        if (strncmp(line, keys[i], strlen(keys[i])) == 0)
        {
            return 1;
        }
    }
    return 0;
}

int binds_save(const Binds *b, const char *ini_path)
{
    static char text[64 * 1024];
    char line[LINE];
    size_t len = 0;
    int d, a, s, ok;
    FILE *f = fopen(ini_path, "r");

    text[0] = 0;
    if (f != NULL)
    {
        while (fgets(line, sizeof(line), f) != NULL)
        {
            size_t n = strlen(line);

            if (is_ours(line))
            {
                continue;
            }
            if (len + n + 2 > sizeof(text))
            {
                fclose(f);
                return 0; /* never cut the file short */
            }
            memcpy(text + len, line, n + 1);
            len += n;
        }
        fclose(f);
        if (len > 0 && text[len - 1] != '\n')
        {
            strcpy(text + len, "\n");
        }
    }
    f = fopen(ini_path, "w");
    if (f == NULL)
    {
        return 0;
    }
    fputs(text, f);
    for (d = 0; d < 2; d++)
    {
        const char *between = "";

        fprintf(f, "%s=", line_keys[d]);
        for (a = 0; a < ACTIONS; a++)
        {
            int n = 0;

            for (s = 0; s < SLOTS; s++)
            {
                char name[32];

                if (b->in[d][a][s] != 0)
                {
                    input_name(d, b->in[d][a][s], 0, name, sizeof(name));
                    fprintf(f, n == 0 ? "%s%s:%s" : "%s%s%s", n == 0 ? between : ",", n == 0 ? action_keys[a] : "", name);
                    between = ";";
                    n++;
                }
            }
        }
        fprintf(f, "\n");
    }
    fprintf(f, "controller=%d\nmouse_invert=%d\n", b->controller, b->invert_mouse);
    ok = !ferror(f);
    return fclose(f) == 0 && ok;
}

unsigned binds_joystick(const XINPUT_STATE *s)
{
    static const struct
    {
        WORD bit;
        int input;
    } buttons[] = {
        {XINPUT_GAMEPAD_A, JOY_A}, {XINPUT_GAMEPAD_B, JOY_B}, {XINPUT_GAMEPAD_X, JOY_X}, {XINPUT_GAMEPAD_Y, JOY_Y},
        {XINPUT_GAMEPAD_LEFT_SHOULDER, JOY_LB}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, JOY_RB},
        {XINPUT_GAMEPAD_BACK, JOY_BACK}, {XINPUT_GAMEPAD_START, JOY_START},
        {XINPUT_GAMEPAD_LEFT_THUMB, JOY_LS}, {XINPUT_GAMEPAD_RIGHT_THUMB, JOY_RS},
        {XINPUT_GAMEPAD_DPAD_UP, JOY_UP}, {XINPUT_GAMEPAD_DPAD_DOWN, JOY_DOWN},
        {XINPUT_GAMEPAD_DPAD_LEFT, JOY_LEFT}, {XINPUT_GAMEPAD_DPAD_RIGHT, JOY_RIGHT}};
    const XINPUT_GAMEPAD *g = &s->Gamepad;
    unsigned r = 0;
    int i;

    for (i = 0; i < (int)(sizeof(buttons) / sizeof(buttons[0])); i++)
    {
        if (g->wButtons & buttons[i].bit)
        {
            r |= 1u << buttons[i].input;
        }
    }
    if (g->bLeftTrigger > 64) r |= 1u << JOY_LT;
    if (g->bRightTrigger > 64) r |= 1u << JOY_RT;
    if (g->sThumbLY > STICK) r |= 1u << JOY_LS_UP;
    if (g->sThumbLY < -STICK) r |= 1u << JOY_LS_DOWN;
    if (g->sThumbLX < -STICK) r |= 1u << JOY_LS_LEFT;
    if (g->sThumbLX > STICK) r |= 1u << JOY_LS_RIGHT;
    if (g->sThumbRY > STICK) r |= 1u << JOY_RS_UP;
    if (g->sThumbRY < -STICK) r |= 1u << JOY_RS_DOWN;
    if (g->sThumbRX < -STICK) r |= 1u << JOY_RS_LEFT;
    if (g->sThumbRX > STICK) r |= 1u << JOY_RS_RIGHT;
    return r;
}
