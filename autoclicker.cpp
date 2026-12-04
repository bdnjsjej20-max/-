// Автокликер для Minecraft (DLL) v3 - с диагностикой
// Z   - включить/выключить (высокий писк = ВКЛ, низкий = ВЫКЛ)
// END - выгрузить DLL
// Лог пишется в %TEMP%\autoclicker_log.txt
//
// Сборка (Visual Studio x64):
//   cl /LD /O2 autoclicker.cpp user32.lib winmm.lib

#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static const int CPS        = 1600;
static const int TOGGLE_KEY = 'Z';
static const int EJECT_KEY  = VK_END;

static HMODULE       g_module = NULL;
static volatile bool g_run    = true;
static volatile bool g_lmb    = false;
static volatile bool g_rmb    = false;
static volatile LONG g_lmbDowns = 0;
static volatile LONG g_rmbDowns = 0;

static CRITICAL_SECTION g_cs;
static char g_logPath[MAX_PATH];

static void Log(const char* fmt, ...)
{
    char msg[400], line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    SYSTEMTIME st;
    GetLocalTime(&st);
    int n = snprintf(line, sizeof(line), "[%02d:%02d:%02d.%03d] %s\r\n",
                     st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);

    EnterCriticalSection(&g_cs);
    HANDLE f = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(f, line, (DWORD)n, &w, NULL);
        CloseHandle(f);
    }
    LeaveCriticalSection(&g_cs);
}

static LRESULT CALLBACK MouseProc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        MSLLHOOKSTRUCT* m = (MSLLHOOKSTRUCT*)lp;
        if (!(m->flags & LLMHF_INJECTED)) {
            switch (wp) {
            case WM_LBUTTONDOWN: g_lmb = true;  InterlockedIncrement(&g_lmbDowns); break;
            case WM_LBUTTONUP:   g_lmb = false; break;
            case WM_RBUTTONDOWN: g_rmb = true;  InterlockedIncrement(&g_rmbDowns); break;
            case WM_RBUTTONUP:   g_rmb = false; break;
            }
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

static UINT SendClick(DWORD down, DWORD up)
{
    INPUT in[2];
    ZeroMemory(in, sizeof(in));
    in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = down;
    in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = up;
    return SendInput(2, in, sizeof(INPUT));
}

static bool GameFocused(DWORD* fgPid)
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (fgPid) *fgPid = pid;
    return fg && pid == GetCurrentProcessId();
}

static DWORD WINAPI ClickThread(LPVOID)
{
    LARGE_INTEGER freq, now, next;
    QueryPerformanceFrequency(&freq);
    LONGLONG step = freq.QuadPart / CPS;
    if (step < 1) step = 1;
    QueryPerformanceCounter(&next);

    bool enabled = false, zPrev = false;
    unsigned long sent = 0, failed = 0;
    DWORD lastErr = 0;
    char prev[200] = "";
    DWORD lastLog = GetTickCount();

    while (g_run) {
        DWORD fgPid = 0;
        bool focused = GameFocused(&fgPid);

        bool z = (GetAsyncKeyState(TOGGLE_KEY) & 0x8000) != 0;
        if (z && !zPrev) {
            Log("Z pressed: focused=%d (own pid=%lu, foreground pid=%lu)",
                focused ? 1 : 0, GetCurrentProcessId(), fgPid);
            if (focused) {
                enabled = !enabled;
                Log("autoclicker %s", enabled ? "ON" : "OFF");
                Beep(enabled ? 1000 : 500, 60);
            }
        }
        zPrev = z;

        if (GetAsyncKeyState(EJECT_KEY) & 0x8000) {
            Log("END pressed, unloading");
            g_run = false;
            break;
        }

        if (enabled && focused && (g_lmb || g_rmb)) {
            QueryPerformanceCounter(&now);
            if (now.QuadPart >= next.QuadPart) {
                if (g_lmb) {
                    if (SendClick(MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP) == 2) sent += 2;
                    else { failed++; lastErr = GetLastError(); }
                }
                if (g_rmb) {
                    if (SendClick(MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP) == 2) sent += 2;
                    else { failed++; lastErr = GetLastError(); }
                }
                next.QuadPart = now.QuadPart + step;
            } else {
                YieldProcessor();
            }
        } else {
            QueryPerformanceCounter(&next);
            Sleep(1);
        }

        // раз в полсекунды пишем состояние, если оно изменилось
        DWORD t = GetTickCount();
        if (t - lastLog >= 500) {
            lastLog = t;
            char cur[200];
            snprintf(cur, sizeof(cur),
                "enabled=%d focused=%d lmb=%d rmb=%d hookLmbDowns=%ld hookRmbDowns=%ld sentEvents=%lu failed=%lu lastErr=%lu",
                enabled ? 1 : 0, focused ? 1 : 0, g_lmb ? 1 : 0, g_rmb ? 1 : 0,
                (long)g_lmbDowns, (long)g_rmbDowns, sent, failed, lastErr);
            if (strcmp(cur, prev) != 0) {
                Log("%s", cur);
                strcpy(prev, cur);
            }
        }
    }
    return 0;
}

static DWORD WINAPI MainThread(LPVOID)
{
    Log("DLL loaded, pid=%lu", GetCurrentProcessId());

    HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, g_module, 0);
    Log("mouse hook: %s (err=%lu)", hook ? "OK" : "FAILED", hook ? 0UL : GetLastError());

    HANDLE clicker = CreateThread(NULL, 0, ClickThread, NULL, 0, NULL);
    Log("click thread: %s", clicker ? "OK" : "FAILED");

    MSG msg;
    while (g_run) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(1);
    }

    if (clicker) { WaitForSingleObject(clicker, 2000); CloseHandle(clicker); }
    if (hook) UnhookWindowsHookEx(hook);
    Log("unloaded");
    FreeLibraryAndExitThread(g_module, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = (HMODULE)inst;
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_cs);
        char tmp[MAX_PATH];
        GetTempPathA(MAX_PATH, tmp);
        snprintf(g_logPath, sizeof(g_logPath), "%sautoclicker_log.txt", tmp);
        HANDLE t = CreateThread(NULL, 0, MainThread, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
