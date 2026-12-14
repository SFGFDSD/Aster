/* Optional host-side, isolated, disposable IEM lab only. Not a hardware test.
 * Oracle VirtualBox 7.2 C bindings and VBoxRT must be supplied separately.
 * Requires the configuration described in docs/VBOX.md and an independent
 * copy of the known-empty disk. Do NOT use an installed VM or ordinary
 * VirtualBox registry. A timeout powers off the throwaway VM and fails.
 */
#include "VBoxCAPIGlue.h"
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
extern int RTR3InitExe(int, char ***, unsigned);
#define F g_pVBoxFuncs
#define CHECK(e)                                                                                             \
    do {                                                                                                     \
        HRESULT hr = (e);                                                                                    \
        if (FAILED(hr)) {                                                                                    \
            fprintf(stderr, "Failed: %s rc=%x\n", #e, (unsigned)hr);                                         \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)
static IConsole *console;
static IKeyboard *keys;
static IMouse *mouse;
static IDisplay *display;
static FILE *meter;
/* Optional read-only display measurement from inside the controller that
 * owns this private IConsole. Never use a bitmap address from a remote
 * attachment. The bitmap reference is held only during one small sample;
 * no raw memory, pointers, clipboard text, or URLs in the trace. */
static long long stamp_us(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now))
        return -1;
    return (long long)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}
static void observe(void) {
    IDisplaySourceBitmap *bitmap = NULL;
    PRUint8 *base = NULL;
    PRUint32 width = 0, height = 0, bits = 0, stride = 0, format = 0;
    long long start = stamp_us();
    HRESULT hr = IDisplay_QuerySourceBitmap(display, 0, &bitmap);
    if (SUCCEEDED(hr) && bitmap)
        hr = IDisplaySourceBitmap_QueryBitmapInfo(bitmap, &base, &width, &height, &bits, &stride, &format);
    unsigned n = 0, sum = 0, sq = 0, dy = 0, hash = 2166136261u;
    if (SUCCEEDED(hr) && bitmap && base && width >= 992 && height >= 598 && width <= 3840 && height <= 2160 &&
        bits == 32 && stride >= width * 4 && stride <= 3840 * 4) {
        /* Same central 840 x 460 and sampling grid as the native GUI trace.
         * 3*140*77*255^2 is less than UINT32_MAX. */
        for (unsigned y = 138; y < 598; y += 6) {
            const PRUint8 *row = base + y * stride;
            for (unsigned x = 152; x < 992; x += 6)
                for (unsigned k = 0; k < 3; ++k) {
                    unsigned v = row[x * 4 + k];
                    n++;
                    sum += v;
                    sq += v * v;
                    hash = (hash ^ v) * 16777619u;
                }
        }
        for (unsigned y = 139; y < 598; ++y) {
            const PRUint8 *row = base + y * stride;
            const PRUint8 *above = row - stride;
            for (unsigned x = 152; x < 992; x += 17)
                dy += abs((int)row[x * 4 + 1] - above[x * 4 + 1]);
        }
    }
    if (bitmap)
        IDisplaySourceBitmap_Release(bitmap);
    fprintf(meter, "%lld\t%lld\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%08x\n", start, stamp_us(), width, height,
            stride, format, n, sum, sq, dy, hash);
}
/* Delays and the overall test budget must use the same clock. Host
 * wall-clock steps must not unexpectedly power down a disposable run. */
static time_t seconds_now(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        perror("clock_gettime");
        exit(2);
    }
    return t.tv_sec;
}
static void events(unsigned ms) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    do {
        F->pfnProcessEventQueue(28);
        clock_gettime(CLOCK_MONOTONIC, &b);
    } while ((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000 < (long)ms);
}
/* Replay numeric instructions from a private lab file. No external
 * clipboard access is needed for the display/pointer exercises. */
static unsigned sw, sh;
static int screen_info(void) {
    PRUint32 bpp, monitor, status, level;
    PRInt32 x, y;
    PRInt64 ts;
    BOOL absolute, host_cursor;
    IGuest *guest = NULL;
    CHECK(IDisplay_GetScreenResolution(display, 0, &sw, &sh, &bpp, &x, &y, &monitor));
    CHECK(IMouse_GetAbsoluteSupported(mouse, &absolute));
    CHECK(IMouse_GetNeedsHostCursor(mouse, &host_cursor));
    CHECK(IConsole_GetGuest(console, &guest));
    CHECK(IGuest_GetFacilityStatus(guest, AdditionsFacilityType_Graphics, &ts, &status));
    CHECK(IGuest_GetAdditionsRunLevel(guest, &level));
    IGuest_Release(guest);
    printf("screen=%ux%ux%u graphics=%u level=%u abs=%d cursor=%d\n", sw, sh, bpp, status, level, absolute,
           host_cursor);
    return 0;
}
static void shot(const char *path) {
    SAFEARRAY *arr = F->pfnSafeArrayOutParamAlloc();
    HRESULT hr = display->lpVtbl->TakeScreenShotToArray(display, 0, sw, sh, BitmapFormat_PNG, &arr->c,
                                                        (PRUint8 **)&arr->pv);
    if (SUCCEEDED(hr)) {
        FILE *s = fopen(path, "wbx");
        if (s) {
            size_t n = fwrite(arr->pv, 1, arr->c, s);
            fclose(s);
            printf("Shot %s bytes=%zu\n", path, n);
        } else
            perror(path);
    } else
        printf("Screenshot unavailable %x\n", hr);
    F->pfnSafeArrayDestroy(arr);
}
int main(int argc, char **argv) {
    if (argc != 2 || strcmp(argv[1], "--boot-disposable-copy"))
        return 2;
    char dir[1600], home[1700], file[1700];
    if (!getcwd(dir, sizeof dir))
        return 2;
    snprintf(home, sizeof home, "%s/config", dir);
    snprintf(file, sizeof file, "%s/Aster.vbox", dir);
    if (!getenv("VBOX_USER_HOME") || strcmp(getenv("VBOX_USER_HOME"), home) || access(file, R_OK) ||
        access("Aster.vdi", R_OK | W_OK) || !access("com1.log", F_OK) || !access("01-desktop.png", F_OK)) {
        fprintf(stderr, "Need fresh isolated test copy and private ./config\n");
        return 2;
    }
    setbuf(stdout, NULL);
    IVirtualBoxClient *client = NULL;
    IVirtualBox *vb = NULL;
    ISession *session = NULL;
    IMachine *vm = NULL;
    IProgress *pr = NULL;
    BSTR name = NULL;
    if (RTR3InitExe(argc, &argv, 0))
        return 4;
    if (VBoxCGlueInit()) {
        fprintf(stderr, "%s\n", g_szVBoxErrMsg);
        return 1;
    }
    CHECK(F->pfnClientInitialize(NULL, &client));
    CHECK(IVirtualBoxClient_get_VirtualBox(client, &vb));
    CHECK(IVirtualBoxClient_get_Session(client, &session));
    F->pfnUtf8ToUtf16("Aster 0.12.0-dev.1", &name);
    CHECK(IVirtualBox_FindMachine(vb, name, &vm));
    F->pfnUtf16Free(name);
    PRUint32 mb = 0, engine = 0;
    BSTR cfg = NULL;
    char *where = NULL;
    CHECK(IMachine_get_MemorySize(vm, &mb));
    CHECK(IMachine_get_VMExecutionEngine(vm, &engine));
    CHECK(IMachine_get_SettingsFilePath(vm, &cfg));
    F->pfnUtf16ToUtf8(cfg, &where);
    if (!where || strcmp(where, file) || mb != 992 || engine != VMExecutionEngine_Recompiler) {
        fprintf(stderr, "Not isolated IEM test configuration\n");
        return 2;
    }
    F->pfnUtf8Free(where);
    F->pfnUtf16Free(cfg);
    printf("Isolated settings verified: %u MiB recompiler %u\n", mb, engine);
    /* This is a headless controller. A separate VirtualBoxVM GUI may attach
     * to the lab machine for window-manager and full-screen testing. */
    F->pfnUtf8ToUtf16("headless", &name);
    CHECK(ISession_SetName(session, name));
    F->pfnUtf16Free(name);
    CHECK(IMachine_LockMachine(vm, session, LockType_VM));
    CHECK(ISession_get_Console(session, &console));
    /* There is no local window in this runner. Reply to the same SDK
     * question as a headless session, so --separate can present a real UI. */
    IEventSource *eventsFrom = NULL;
    IEventListener *headless = NULL;
    PRUint32 type = VBoxEventType_OnCanShowWindow;
    CHECK(IConsole_GetEventSource(console, &eventsFrom));
    CHECK(IEventSource_CreateListener(eventsFrom, &headless));
    CHECK(eventsFrom->lpVtbl->RegisterListener(eventsFrom, headless, 1, &type, 0));
    CHECK(IConsole_PowerUp(console, &pr));
    BOOL ok = 0;
    while (!ok) {
        events(100);
        CHECK(IProgress_GetCompleted(pr, &ok));
    }
    LONG result = 0;
    CHECK(IProgress_GetResultCode(pr, &result));
    printf("PowerUp %x\n", result);
    if (result)
        return 1;
    IProgress_Release(pr);
    CHECK(IConsole_GetKeyboard(console, &keys));
    CHECK(IConsole_GetMouse(console, &mouse));
    CHECK(IConsole_GetDisplay(console, &display));
    FILE *instructions = fopen("commands", "r");
    unsigned step = 0;
    time_t start = seconds_now();
    while (instructions && seconds_now() - start < 1800) {
        PRUint32 state;
        if (meter) {
            F->pfnProcessEventQueue(4);
            observe();
        } else
            events(26);
        IEvent *ev = NULL;
        if (SUCCEEDED(IEventSource_GetEvent(eventsFrom, headless, 0, &ev)) && ev) {
            ICanShowWindowEvent *show = NULL;
            const nsID iid = ICANSHOWWINDOWEVENT_IID;
            if (SUCCEEDED(IEvent_QueryInterface(ev, &iid, (void **)&show)) && show) {
                ICanShowWindowEvent_AddVeto(show, NULL);
                ICanShowWindowEvent_Release(show);
                puts("No runner UI; separate console requested");
            }
            IEventSource_EventProcessed(eventsFrom, headless, ev);
            IEvent_Release(ev);
        }
        CHECK(IConsole_GetState(console, &state));
        if (state == MachineState_PoweredOff) {
            puts("PoweredOff");
            events(6500); /* let a separate GUI detach before releasing its session */
            break;
        }
        if (state == MachineState_Aborted)
            break;
        char line[180], name[48], kind;
        int a = 0, b = 0, c = 0, d = 0;
        if (!fgets(line, sizeof line, instructions)) {
            clearerr(instructions);
            continue;
        }
        if (sscanf(line, " %c%d%d%d%d", &kind, &a, &b, &c, &d) < 1)
            continue;
        printf("@%lds %s", seconds_now() - start, line);
        switch (kind) {
            case 'a': CHECK(IMouse_PutMouseEventAbsolute(mouse, a, b, d, 0, c)); break;
            case 'r': CHECK(IMouse_PutMouseEvent(mouse, a, b, d, 0, c)); break;
            case 'd': CHECK(IDisplay_SetVideoModeHint(display, 0, 1, 0, 0, 0, a, b, 32, 1)); break;
            case 'o':
                if (meter) {
                    fclose(meter);
                    meter = NULL;
                }
                if (a > 0 && a <= 9999) {
                    snprintf(name, sizeof name, "during-%02u.tsv", (unsigned)a);
                    meter = fopen(name, "wx");
                    if (!meter) {
                        perror(name);
                        break;
                    }
                    fputs("start_us\tend_us\tw\th\tstride\tformat\tn\tsum\tsumsq\tstep\thash\n", meter);
                }
                break;
            case 'i':
                if (screen_info())
                    goto stop;
                break;
            case 'p':
                if (screen_info() || !sw || !sh || sw > 4096 || sh > 2400)
                    goto stop;
                snprintf(name, sizeof name, "frame-%02u.png", (unsigned)a);
                shot(name);
                break;
            case 'k': CHECK(IKeyboard_PutScancode(keys, a)); break;
            case 'w': events(a > 0 && a < 60000 ? a : 200); break;
            case 'q': goto stop;
            default: goto stop;
        }
        printf("ok=%u\n", ++step);
    }
stop:;
    if (meter)
        fclose(meter);
    PRUint32 state;
    IConsole_GetState(console, &state);
    int result2 = state != MachineState_PoweredOff;
    if (result2) {
        puts("time limit: ending disposable VM");
        if (SUCCEEDED(IConsole_PowerDown(console, &pr))) {
            IProgress_WaitForCompletion(pr, 60000);
            IProgress_Release(pr);
        }
    }
    IEventSource_UnregisterListener(eventsFrom, headless);
    IEventListener_Release(headless);
    IEventSource_Release(eventsFrom);
    IDisplay_Release(display);
    IMouse_Release(mouse);
    IKeyboard_Release(keys);
    IConsole_Release(console);
    ISession_UnlockMachine(session);
    IMachine_Release(vm);
    ISession_Release(session);
    IVirtualBox_Release(vb);
    IVirtualBoxClient_Release(client);
    F->pfnClientUninitialize();
    VBoxCGlueTerm();
    return result2;
}
