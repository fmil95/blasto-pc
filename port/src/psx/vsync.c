/*
 * vsync.c: the monitor's vertical blank, as a clock for the emulated one.
 *
 * With vsync on, every frame reaches the screen at a vertical blank of
 * the monitor. If the game's 59.94 Hz blank ran on its own timer, the two
 * would drift apart and frames would stay up for one or three refreshes
 * instead of two. A thread waits for the monitor's blanks here
 * (IDXGIOutput::WaitForVBlank) and reports them, every n-th one when the
 * monitor runs at a multiple of 60 Hz, so the game's blank falls on the
 * monitor's. When the monitor is at no such rate, or its blanks cannot
 * be had, vsync_ticking() says so and the timer is used.
 */
#define COBJMACROS
#include <windows.h>
#include <dxgi.h>
#include <math.h>

#include "psx_internal.h"

static HWND vs_window;
static HANDLE vs_event;              /* set at each reported blank */
static volatile LONG vs_tick;        /* a blank is waiting to be taken */
static volatile LONG vs_good;        /* the monitor's rate suits */
static volatile LONG vs_stop;

/* The output (monitor) the window is on, or NULL. */
static IDXGIOutput *find_output(IDXGIFactory1 *factory, HMONITOR monitor)
{
    IDXGIAdapter1 *adapter;
    UINT a, o;

    for (a = 0; IDXGIFactory1_EnumAdapters1(factory, a, &adapter) == S_OK; a++)
    {
        IDXGIOutput *output;

        for (o = 0; IDXGIAdapter1_EnumOutputs(adapter, o, &output) == S_OK; o++)
        {
            DXGI_OUTPUT_DESC desc;

            if (SUCCEEDED(IDXGIOutput_GetDesc(output, &desc)) && desc.Monitor == monitor)
            {
                IDXGIAdapter1_Release(adapter);
                return output;
            }
            IDXGIOutput_Release(output);
        }
        IDXGIAdapter1_Release(adapter);
    }
    return NULL;
}

static DWORD WINAPI vsync_thread(LPVOID unused)
{
    IDXGIFactory1 *factory = NULL;
    IDXGIOutput *output = NULL;
    HMONITOR monitor = NULL;
    double last = 0, interval = 0;
    int every = 1, count = 0, checked = 0, samples = 0, told = -1;

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory)))
    {
        return 0;
    }
    while (!vs_stop)
    {
        double now;

        /* follow the window to another monitor */
        if (checked-- <= 0)
        {
            HMONITOR m = MonitorFromWindow(vs_window, MONITOR_DEFAULTTONEAREST);

            checked = 60;
            if (m != monitor || output == NULL)
            {
                if (output != NULL)
                {
                    IDXGIOutput_Release(output);
                }
                monitor = m;
                output = find_output(factory, monitor);
                interval = 0;
                last = 0;
                samples = 0;
                told = -1;
                InterlockedExchange(&vs_good, 0);
            }
        }
        if (output == NULL || FAILED(IDXGIOutput_WaitForVBlank(output)))
        {
            InterlockedExchange(&vs_good, 0);
            Sleep(100);
            checked = 0;
            continue;
        }
        now = psx_time();
        if (last != 0)
        {
            double d = now - last;

            /* a smoothed refresh period; a missed blank is not a period */
            if (d > 0.002 && d < 0.05)
            {
                interval = interval == 0 ? d : interval + (d - interval) * 0.05;
                samples++;
            }
            if (samples >= 120)
            {
                double rate = 1.0 / interval;
                int n = (int)floor(rate / 59.94 + 0.5);

                if (n >= 1 && n <= 4 && fabs(rate / n - 59.94) < 1.5)
                {
                    if (n != every)
                    {
                        every = n;
                        count = 0;
                    }
                    InterlockedExchange(&vs_good, 1);
                }
                else
                {
                    InterlockedExchange(&vs_good, 0);
                }
                if (told != vs_good)
                {
                    told = vs_good;
                    if (vs_good)
                    {
                        psx_log("vsync: monitor at %.2f Hz, the game's refresh follows it\n", rate);
                    }
                    else
                    {
                        psx_log("vsync: monitor at %.2f Hz, not a multiple of 60: the game's 30 frames a second "
                                "cannot be shown evenly (display=fullscreen with resolution=...@60 switches it to 60 Hz)\n",
                                rate);
                    }
                }
            }
        }
        last = now;
        if (++count >= every)
        {
            count = 0;
            InterlockedExchange(&vs_tick, 1);
            SetEvent(vs_event);
        }
    }
    if (output != NULL)
    {
        IDXGIOutput_Release(output);
    }
    IDXGIFactory1_Release(factory);
    return 0;
}

void vsync_start(void *window, void *wake)
{
    vs_window = (HWND)window;
    vs_event = (HANDLE)wake;
    CloseHandle(CreateThread(NULL, 0, vsync_thread, NULL, 0, NULL));
}

int vsync_ticking(void)
{
    return vs_good != 0;
}

int vsync_take_tick(void)
{
    return InterlockedExchange(&vs_tick, 0) != 0;
}
