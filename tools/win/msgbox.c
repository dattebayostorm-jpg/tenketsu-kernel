/* A Windows (GUI subsystem) program: starts at WinMain and shows a message box. */
#include <windows.h>
int WINAPI WinMain(HINSTANCE h, HINSTANCE prev, LPSTR cmd, int show) {
    (void)h; (void)prev; (void)cmd; (void)show;
    MessageBoxA(NULL, "Hello from a Windows app running on Tenketsu OS!", "Tenketsu", MB_OK | MB_ICONINFORMATION);
    return 0;
}
