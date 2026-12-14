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
static void events(unsigned ms) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    do {
        F->pfnProcessEventQueue(28);
        clock_gettime(CLOCK_MONOTONIC, &b);
    } while ((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000 < (long)ms);
}
static void key(int code) {
    IKeyboard_PutScancode(keys, code);
    events(260);
    IKeyboard_PutScancode(keys, code | 128);
    events(300);
}
static void shot(const char *path) {
    SAFEARRAY *arr = F->pfnSafeArrayOutParamAlloc();
    HRESULT hr = display->lpVtbl->TakeScreenShotToArray(display, 0, 1280, 800, BitmapFormat_PNG, &arr->c,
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
    CHECK(IMachine_LockMachine(vm, session, LockType_VM));
    CHECK(ISession_get_Console(session, &console));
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
    unsigned step = 0;
    time_t start = time(NULL), next = 0;
    int target = 0;
    while (time(NULL) - start < 650) {
        PRUint32 state;
        events(400);
        CHECK(IConsole_GetState(console, &state));
        if (state == MachineState_PoweredOff) {
            puts("PoweredOff");
            break;
        }
        if (state == MachineState_Aborted) {
            puts("Aborted");
            break;
        }
        if (time(NULL) < next)
            continue;
        /* The interpreter can spend a long time in one paint. Allow at least
   * two more diagnostic ticks after each key before taking another shot. */
        if (step <= 5) {
            FILE *s = fopen("com1.log", "rb");
            if (!s)
                continue;
            char line[512];
            int ticks = 0;
            while (fgets(line, sizeof line, s)) {
                if (!step && strstr(line, "desktop ready")) {
                    step = 1;
                    next = time(NULL) + 24;
                }
                if (!strncmp(line, "[sample]", 8))
                    ticks++;
            }
            fclose(s);
            if (!step || time(NULL) < next)
                continue;
            if (target && ticks < target && time(NULL) - next < 150)
                continue;
            target = ticks + 3;
        }
        if (step) {
            printf("Step %u at %lds\n", step, time(NULL) - start);
            switch (step++) {
                case 1:
                    shot("01-desktop.png");
                    key(67);
                    events(4500);
                    key(60);
                    next = time(NULL) + 18;
                    break;
                case 2:
                    shot("02-files.png");
                    key(59);
                    next = time(NULL) + 17;
                    break;
                case 3:
                    shot("03-web.png");
                    key(64);
                    next = time(NULL) + 19;
                    break;
                case 4:
                    shot("04-settings.png");
                    key(88);
                    next = time(NULL) + 15;
                    break;
                case 5:
                    for (int j = 0; j < 6; j++) {
                        IMouse_PutMouseEvent(mouse, -97, 62, 0, 0, 0);
                        events(110);
                    }
                    next = time(NULL) + 3;
                    break;
                case 6:
                    IMouse_PutMouseEvent(mouse, 0, 0, 0, 0, 1);
                    events(650);
                    IMouse_PutMouseEvent(mouse, 0, 0, 0, 0, 0);
                    next = time(NULL) + 13;
                    break;
                case 7:
                    shot("05-launch.png");
                    for (int j = 0; j < 5; j++) {
                        IMouse_PutMouseEvent(mouse, 84, -13, 0, 0, 0);
                        events(120);
                    }
                    events(1200);
                    IMouse_PutMouseEvent(mouse, 0, 0, 0, 0, 1);
                    events(510);
                    IMouse_PutMouseEvent(mouse, 0, 0, 0, 0, 0);
                    next = time(NULL) + 14;
                    break;
                case 8:
                    shot("06-power.png");
                    key(28);
                    next = time(NULL) + 85;
                    break;
                case 9: shot("07-last.png"); goto stop;
                default: goto stop;
            }
        }
    }
stop:;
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
