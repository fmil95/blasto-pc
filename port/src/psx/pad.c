/*
 * pad.c: controllers. The BIOS filled the buffers given to InitPAD at each
 * vertical blank; here keyboard and XInput state is written there in the
 * same format (status, id, active-low button bits).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdlib.h>
#include <string.h>

#include "psx_internal.h"

/* PS1 button bits, as read from buffer bytes 2-3 (active low). */
enum
{
    PAD_SELECT = 0x0001,
    PAD_L3 = 0x0002,
    PAD_R3 = 0x0004,
    PAD_START = 0x0008,
    PAD_UP = 0x0010,
    PAD_RIGHT = 0x0020,
    PAD_DOWN = 0x0040,
    PAD_LEFT = 0x0080,
    PAD_L2 = 0x0100,
    PAD_R2 = 0x0200,
    PAD_L1 = 0x0400,
    PAD_R1 = 0x0800,
    PAD_TRIANGLE = 0x1000,
    PAD_CIRCLE = 0x2000,
    PAD_CROSS = 0x4000,
    PAD_SQUARE = 0x8000,
};

static u_char *pad_buf[2];
static long pad_len[2];
static int pad_started;
static volatile unsigned keys;

static const struct
{
    int vk;
    unsigned bit;
} keymap[] = {
    /* platform.c passes left and right Shift/Ctrl apart, and the mouse
     * buttons as VK_LBUTTON, VK_MBUTTON and VK_RBUTTON */
    {'W', PAD_UP},            {VK_UP, PAD_UP},     /* move */
    {'S', PAD_DOWN},          {VK_DOWN, PAD_DOWN},
    {'A', PAD_LEFT},          {VK_LEFT, PAD_LEFT},
    {'D', PAD_RIGHT},         {VK_RIGHT, PAD_RIGHT},
    {VK_RETURN, PAD_START},   {'M', PAD_SELECT},  /* map */
    {VK_ESCAPE, PAD_TRIANGLE}, {'E', PAD_TRIANGLE}, /* use: red switches; back in menus */
    {VK_SPACE, PAD_CROSS},    /* jump */
    {VK_LCONTROL, PAD_R1},    /* walk */
    {VK_LSHIFT, PAD_L2},      /* strafe left */
    {VK_RSHIFT, PAD_R2},      /* strafe right */
    {VK_LBUTTON, PAD_SQUARE},                     /* shoot */
    {VK_MBUTTON, PAD_CIRCLE}, {'X', PAD_CIRCLE},  /* special weapon */
    {VK_RBUTTON, PAD_L1},     {'Q', PAD_L1},      /* aim */
};

/* Lets go of every key, when the window loses the keyboard. */
void psx_pad_release(void)
{
    keys = 0;
}

void psx_pad_key(int vk, int down)
{
    int i;

    for (i = 0; i < (int)(sizeof(keymap) / sizeof(keymap[0])); i++)
    {
        if (keymap[i].vk == vk)
        {
            if (down)
            {
                keys |= keymap[i].bit;
            }
            else
            {
                keys &= ~keymap[i].bit;
            }
        }
    }
}

static unsigned xinput_buttons(int index, int *connected)
{
    XINPUT_STATE s;
    unsigned b = 0;
    WORD w;

    *connected = 0;
    if (XInputGetState(index, &s) != ERROR_SUCCESS)
    {
        return 0;
    }
    *connected = 1;
    w = s.Gamepad.wButtons;
    if (w & XINPUT_GAMEPAD_DPAD_UP) b |= PAD_UP;
    if (w & XINPUT_GAMEPAD_DPAD_DOWN) b |= PAD_DOWN;
    if (w & XINPUT_GAMEPAD_DPAD_LEFT) b |= PAD_LEFT;
    if (w & XINPUT_GAMEPAD_DPAD_RIGHT) b |= PAD_RIGHT;
    if (w & XINPUT_GAMEPAD_START) b |= PAD_START;
    if (w & XINPUT_GAMEPAD_BACK) b |= PAD_SELECT;
    if (w & XINPUT_GAMEPAD_LEFT_THUMB) b |= PAD_L3;
    if (w & XINPUT_GAMEPAD_RIGHT_THUMB) b |= PAD_R3;
    if (w & XINPUT_GAMEPAD_LEFT_SHOULDER) b |= PAD_L1;
    if (w & XINPUT_GAMEPAD_RIGHT_SHOULDER) b |= PAD_R1;
    if (w & XINPUT_GAMEPAD_A) b |= PAD_CROSS;
    if (w & XINPUT_GAMEPAD_B) b |= PAD_CIRCLE;
    if (w & XINPUT_GAMEPAD_X) b |= PAD_SQUARE;
    if (w & XINPUT_GAMEPAD_Y) b |= PAD_TRIANGLE;
    if (s.Gamepad.bLeftTrigger > 64) b |= PAD_L2;
    if (s.Gamepad.bRightTrigger > 64) b |= PAD_R2;
    /* left stick as the d-pad while the port reports a digital pad */
    if (s.Gamepad.sThumbLY > 16000) b |= PAD_UP;
    if (s.Gamepad.sThumbLY < -16000) b |= PAD_DOWN;
    if (s.Gamepad.sThumbLX < -16000) b |= PAD_LEFT;
    if (s.Gamepad.sThumbLX > 16000) b |= PAD_RIGHT;
    return b;
}

/* Scripted input for testing: BLASTO_INPUT="900+10=START,1500+5=CROSS"
 * holds START on pad 1 from vertical blank 900 for 10 blanks, and so on. */
static const struct
{
    const char *name;
    unsigned bit;
} button_names[] = {
    {"SELECT", PAD_SELECT}, {"START", PAD_START},       {"UP", PAD_UP},         {"RIGHT", PAD_RIGHT},
    {"DOWN", PAD_DOWN},     {"LEFT", PAD_LEFT},         {"L2", PAD_L2},         {"R2", PAD_R2},
    {"L1", PAD_L1},         {"R1", PAD_R1},             {"TRIANGLE", PAD_TRIANGLE}, {"CIRCLE", PAD_CIRCLE},
    {"CROSS", PAD_CROSS},   {"SQUARE", PAD_SQUARE},
};

static unsigned scripted_buttons(void)
{
    static const char *script;
    static int loaded;
    const char *p;
    unsigned bits = 0;

    if (!loaded)
    {
        loaded = 1;
        script = getenv("BLASTO_INPUT");
    }
    for (p = script; p != NULL && *p != 0;)
    {
        char *end;
        unsigned long at = strtoul(p, &end, 10), len = 1;
        size_t n;
        int i;

        if (*end == '+')
        {
            len = strtoul(end + 1, &end, 10);
        }
        if (*end != '=')
        {
            break;
        }
        p = end + 1;
        n = strcspn(p, ",");
        for (i = 0; i < (int)(sizeof(button_names) / sizeof(button_names[0])); i++)
        {
            if (strlen(button_names[i].name) == n && _strnicmp(p, button_names[i].name, n) == 0 &&
                psx_vblank_count >= at && psx_vblank_count < at + len)
            {
                bits |= button_names[i].bit;
            }
        }
        p += n;
        if (*p == ',')
        {
            p++;
        }
    }
    return bits;
}

/* Hardware thread, each vertical blank. */
void psx_pad_vblank(void)
{
    int port;

    if (!pad_started)
    {
        return;
    }
    for (port = 0; port < 2; port++)
    {
        u_char *b = pad_buf[port];
        unsigned bits = 0;
        int connected = 0;

        if (b == NULL || pad_len[port] < 4)
        {
            continue;
        }
        bits = xinput_buttons(port, &connected);
        if (port == 0)
        {
            bits |= keys | scripted_buttons();
            connected = 1;
        }
        if (!connected)
        {
            b[0] = 0xFF;
            continue;
        }
        b[0] = 0x00;
        b[1] = 0x41; /* digital pad, one halfword of data */
        b[2] = (u_char)~bits;
        b[3] = (u_char)(~bits >> 8);
    }
}

PSXAPI long InitPAD(char *bufA, long lenA, char *bufB, long lenB)
{
    pad_buf[0] = (u_char *)bufA;
    pad_len[0] = lenA;
    pad_buf[1] = (u_char *)bufB;
    pad_len[1] = lenB;
    if (bufA != NULL && lenA > 0)
    {
        bufA[0] = (char)0xFF;
    }
    if (bufB != NULL && lenB > 0)
    {
        bufB[0] = (char)0xFF;
    }
    return 1;
}

PSXAPI long StartPAD(void)
{
    pad_started = 1;
    return 1;
}

PSXAPI void StopPAD(void)
{
    pad_started = 0;
}

PSXAPI void ChangeClearPAD(long val)
{
}

PSXAPI void EnablePAD(void)
{
    pad_started = 1;
}

PSXAPI void DisablePAD(void)
{
    pad_started = 0;
}
