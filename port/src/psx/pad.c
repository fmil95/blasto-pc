/*
 * pad.c: controllers. The BIOS filled the buffers given to InitPAD at each
 * vertical blank; here keyboard, mouse and XInput state is written there in the
 * same format (status, id, active-low button bits).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdlib.h>
#include <string.h>

#include "binds.h"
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

/* ---- keys, mouse buttons and controller buttons -------------------------------- */

/* Every input has a number: keys and the mouse as in binds.h, then the
 * controller's. binds.c reads what they do from blasto.ini. */
#define JOY_INPUT(i) (KEY_INPUTS + (i))
#define INPUTS       JOY_INPUT(JOY_INPUTS)
#define QUICK_BLANKS 5 /* a quick click lasts long enough for the game to see it */

static Binds binds;
static volatile LONG held[INPUTS];
static volatile LONG quick[INPUTS]; /* blanks it still counts as held */

static const unsigned button_bits[ACTIONS] = {
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_SQUARE, PAD_CROSS, PAD_CIRCLE,
    PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_START, PAD_SELECT};

static void load_binds(void)
{
    static int loaded;

    if (!loaded)
    {
        loaded = 1;
        binds_load(&binds, psx_ini_path());
    }
}

/* Lets go of every key, when the window loses the keyboard. */
void psx_pad_release(void)
{
    int i;

    for (i = 0; i < KEY_INPUTS; i++)
    {
        held[i] = 0;
    }
}

/* platform.c passes left and right Shift and Ctrl apart */
void psx_pad_key(int vk, int down)
{
    if (vk > 0 && vk < 256)
    {
        held[vk] = down != 0;
    }
}

/* button: Windows' code for it, VK_LBUTTON and so on */
void psx_pad_mouse(int button, int down)
{
    held[button] = down != 0;
    if (down)
    {
        quick[button] = QUICK_BLANKS;
    }
}

/* notches: away from the player is positive */
void psx_pad_wheel(int notches)
{
    quick[notches > 0 ? KEY_WHEEL_UP : KEY_WHEEL_DOWN] = QUICK_BLANKS;
}

/* What the player's controller does since the last blank. */
static void read_controller(void)
{
    static int absent; /* asking for a missing controller is slow: not at every blank */
    XINPUT_STATE s;
    unsigned now = 0;
    int i;

    if (binds.controller == 0 || (absent > 0 && --absent > 0))
    {
        return;
    }
    if (XInputGetState(binds.controller - 1, &s) == ERROR_SUCCESS)
    {
        now = binds_joystick(&s);
    }
    else
    {
        absent = 120;
    }
    for (i = 1; i < JOY_INPUTS; i++)
    {
        held[JOY_INPUT(i)] = now >> i & 1;
    }
}

/* The PS1 buttons that the player's inputs are. Escape is always Triangle too, the way back in menus. */
static unsigned bound_buttons(void)
{
    unsigned bits = held[VK_ESCAPE] ? PAD_TRIANGLE : 0;
    int d, a, s;

    for (d = 0; d < 2; d++)
    {
        for (a = 0; a < ACTIONS; a++)
        {
            for (s = 0; s < SLOTS; s++)
            {
                int in = binds.in[d][a][s];

                if (in != 0)
                {
                    in = d == DEV_JOY ? JOY_INPUT(in) : in;
                    bits |= held[in] || quick[in] > 0 ? button_bits[a] : 0;
                }
            }
        }
    }
    return bits;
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

/* Hardware thread, each vertical blank. The game is for one player: pad 2 is
 * never there. */
void psx_pad_vblank(void)
{
    u_char *b = pad_buf[0];
    unsigned bits;
    int i;

    if (!pad_started)
    {
        return;
    }
    read_controller();
    bits = bound_buttons() | scripted_buttons();
    if (b != NULL && pad_len[0] >= 4)
    {
        b[0] = 0x00;
        b[1] = 0x41; /* digital pad, one halfword of data */
        b[2] = (u_char)~bits;
        b[3] = (u_char)(~bits >> 8);
    }
    if (pad_buf[1] != NULL && pad_len[1] >= 4)
    {
        pad_buf[1][0] = 0xFF;
    }
    for (i = 0; i < INPUTS; i++)
    {
        if (quick[i] > 0)
        {
            quick[i]--;
        }
    }
}

PSXAPI long InitPAD(char *bufA, long lenA, char *bufB, long lenB)
{
    load_binds();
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
