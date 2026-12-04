// Простой автокликер для Minecraft (DLL)
// Z  - включить/выключить
// END - выгрузить DLL из процесса
// Работает, пока зажата ЛКМ и/или ПКМ и окно игры активно.
//
// Сборка (x64, MinGW):
//   x86_64-w64-mingw32-g++ -shared -O2 -static -o autoclicker.dll autoclicker.cpp -lwinmm
// Сборка (Visual Studio, Developer Command Prompt x64):
//   cl /LD /O2 autoclicker.cpp user32.lib winmm.lib

#include <windows.h>
#include <string.h>

static const int CPS        = 1600;  // кликов в секунду
static const int TOGGLE_KEY = 'Z';
static const int EJECT_KEY  = VK_END;

static HMODULE g_module = NULL;

static BOOL CALLBACK EnumProc(HWND h, LPARAM lp)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER) != NULL)
        return TRUE;

    char cls[64] = {0};
    GetClassNameA(h, cls, sizeof(cls));
    if (strcmp(cls, "GLFW30") == 0 || strcmp(cls, "LWJGL") == 0) {
        *(HWND*)lp = h;
        return FALSE;
    }
    // запасной вариант: первое видимое окно процесса
    if (*(HWND*)lp == NULL) *(HWND*)lp = h;
    return TRUE;
}

static HWND FindGameWindow()
{
    HWND h = NULL;
    EnumWindows(EnumProc, (LPARAM)&h);
    return h;
}

static void Click(HWND hwnd, UINT down, UINT up, WPARAM mk)
{
    POINT p;
    GetCursorPos(&p);
    ScreenToClient(hwnd, &p);
    LPARAM pos = MAKELPARAM((short)p.x, (short)p.y);
    PostMessageA(hwnd, down, mk, pos);
    PostMessageA(hwnd, up, 0, pos);
}

static DWORD WINAPI Worker(LPVOID)
{
    timeBeginPeriod(1);

    LARGE_INTEGER freq, now, next;
    QueryPerformanceFrequency(&freq);
    const LONGLONG step = freq.QuadPart / CPS > 0 ? freq.QuadPart / CPS : 1;

    HWND hwnd = NULL;
    bool enabled = false, zPrev = false;
    QueryPerformanceCounter(&next);

    while (true) {
        if (!hwnd || !IsWindow(hwnd)) hwnd = FindGameWindow();

        if (GetAsyncKeyState(EJECT_KEY) & 0x8000) break;

        bool focused = hwnd && GetForegroundWindow() == hwnd;
        bool z = (GetAsyncKeyState(TOGGLE_KEY) & 0x8000) != 0;
        if (z && !zPrev && focused) enabled = !enabled;
        zPrev = z;

        bool lmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool rmb = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;

        if (enabled && focused && (lmb || rmb)) {
            QueryPerformanceCounter(&now);
            if (now.QuadPart >= next.QuadPart) {
                if (lmb) Click(hwnd, WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON);
                if (rmb) Click(hwnd, WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON);
                next.QuadPart = now.QuadPart + step;
            } else {
                YieldProcessor();
            }
        } else {
            QueryPerformanceCounter(&next);
            Sleep(1);
        }
    }

    timeEndPeriod(1);
    FreeLibraryAndExitThread(g_module, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = (HMODULE)inst;
        DisableThreadLibraryCalls(inst);
        HANDLE t = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
