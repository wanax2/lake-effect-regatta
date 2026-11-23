// Lake Effect Regatta — Windows entry point: Win32 window, OpenGL 3.3 core context, main loop
#include "game.h"
#include "audio.h"
#include "perf.h"
#include <windowsx.h>
#include <cstdio>
#include <cstring>
#include <cmath>

#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x0001
#define WGL_DRAW_TO_WINDOW_ARB 0x2001
#define WGL_SUPPORT_OPENGL_ARB 0x2010
#define WGL_DOUBLE_BUFFER_ARB 0x2011
#define WGL_PIXEL_TYPE_ARB 0x2013
#define WGL_TYPE_RGBA_ARB 0x202B
#define WGL_COLOR_BITS_ARB 0x2014
#define WGL_DEPTH_BITS_ARB 0x2022
#define WGL_STENCIL_BITS_ARB 0x2023
#define WGL_SAMPLE_BUFFERS_ARB 0x2041
#define WGL_SAMPLES_ARB 0x2042
#define WGL_FRAMEBUFFER_SRGB_CAPABLE_ARB 0x20A9
typedef HGLRC(WINAPI* PFNCREATECTX)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNCHOOSEPF)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);
typedef BOOL(WINAPI* PFNSWAPINT)(int);

// Laptops with two GPUs (NVIDIA Optimus, AMD switchable graphics) run a program on the slow integrated one unless it exports
// these two symbols; with them the drivers pick the discrete GPU.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

using namespace lfx;
static Game* g_game = nullptr;
static bool g_running = true;
static HWND g_hwnd;
static WINDOWPLACEMENT g_wp = {sizeof(g_wp)};

static void toggleFullscreen(HWND h) {
  DWORD style = GetWindowLong(h, GWL_STYLE);
  if (style & WS_OVERLAPPEDWINDOW) {
    MONITORINFO mi = {sizeof(mi)};
    if (GetWindowPlacement(h, &g_wp) && GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi)) {
      SetWindowLong(h, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
      SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
  } else {
    SetWindowLong(h, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
    SetWindowPlacement(h, &g_wp);
    SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
  }
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  Game* g = g_game;
  switch (m) {
    case WM_CLOSE: g_running = false; return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
      if (g) g->key((int)w, true, (l >> 30) & 1);
      if (m == WM_SYSKEYDOWN && w == VK_F4) g_running = false;
      return 0;
    case WM_KEYUP: case WM_SYSKEYUP: if (g) g->key((int)w, false, false); return 0;
    case WM_KILLFOCUS: if (g) g->focusLost(); return 0;
    case WM_MOUSEMOVE: if (g) { g->ui.in.mx = (float)GET_X_LPARAM(l); g->ui.in.my = (float)GET_Y_LPARAM(l); } return 0;
    case WM_LBUTTONDOWN: SetCapture(h); if (g) { g->ui.in.down = true; g->ui.in.pressed = true; } return 0;
    case WM_LBUTTONUP: ReleaseCapture(); if (g) { g->ui.in.down = false; g->ui.in.released = true; } return 0;
    case WM_MOUSEWHEEL: if (g) g->ui.in.wheel += GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA; return 0;
    case WM_SYSCOMMAND: if ((w & 0xfff0) == SC_KEYMENU) return 0; break;  // no beep / menu on Alt
  }
  return DefWindowProc(h, m, w, l);
}

static float dpiScale(HWND h) {
  typedef UINT(WINAPI * GDFW)(HWND);
  HMODULE u = GetModuleHandleA("user32.dll");
  GDFW f = u ? (GDFW)(void*)GetProcAddress(u, "GetDpiForWindow") : nullptr;
  if (f) { UINT d = f(h); if (d) return d / 96.0f; }
  HDC dc = GetDC(h); int d = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(h, dc); return d > 0 ? d / 96.0f : 1.0f;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
  {  // per-monitor DPI awareness where available
    typedef BOOL(WINAPI * SPDAC)(HANDLE);
    HMODULE u = GetModuleHandleA("user32.dll");
    SPDAC f = u ? (SPDAC)(void*)GetProcAddress(u, "SetProcessDpiAwarenessContext") : nullptr;
    if (!f || !f((HANDLE)-4)) SetProcessDPIAware();
  }
  WNDCLASSA wc = {}; wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = WndProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1)); if (!wc.hIcon) wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
  wc.lpszClassName = "LakeEffectRegatta";
  RegisterClassA(&wc);
  // dummy window/context to fetch WGL extensions
  HWND dw = CreateWindowA("LakeEffectRegatta", "", WS_OVERLAPPEDWINDOW, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
  HDC ddc = GetDC(dw);
  PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
  pfd.cDepthBits = 24; pfd.cStencilBits = 8;
  SetPixelFormat(ddc, ChoosePixelFormat(ddc, &pfd), &pfd);
  HGLRC drc = wglCreateContext(ddc); wglMakeCurrent(ddc, drc);
  PFNCREATECTX createCtx = (PFNCREATECTX)(void*)wglGetProcAddress("wglCreateContextAttribsARB");
  PFNCHOOSEPF choosePF = (PFNCHOOSEPF)(void*)wglGetProcAddress("wglChoosePixelFormatARB");
  PFNSWAPINT swapInt = (PFNSWAPINT)(void*)wglGetProcAddress("wglSwapIntervalEXT");
  bool tearCtl = false;   // WGL_EXT_swap_control_tear: adaptive vsync (sync when on time, do not wait a whole extra refresh when late)
  { typedef const char*(WINAPI * PFNEXTS)(); PFNEXTS ge = (PFNEXTS)(void*)wglGetProcAddress("wglGetExtensionsStringEXT"); const char* e = ge ? ge() : nullptr; tearCtl = e && std::strstr(e, "WGL_EXT_swap_control_tear"); }
  wglMakeCurrent(nullptr, nullptr); wglDeleteContext(drc); ReleaseDC(dw, ddc); DestroyWindow(dw);
  if (!createCtx) { MessageBoxA(nullptr, "This PC's graphics driver does not support OpenGL 3.3. Please update your graphics driver.", "Lake Effect Regatta", MB_ICONERROR); return 1; }

  RECT rc = {0, 0, 1600, 900};
  int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
  if (rc.right > sw * 0.9) { rc.right = (LONG)(sw * 0.9); rc.bottom = (LONG)(rc.right * 9 / 16); }
  AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
  int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
  g_hwnd = CreateWindowA("LakeEffectRegatta", "Lake Effect Regatta", WS_OVERLAPPEDWINDOW, (sw - ww) / 2, std::max(0, (sh - wh) / 2), ww, wh, nullptr, nullptr, inst, nullptr);
  HDC dc = GetDC(g_hwnd);
  int pf = 0; UINT n = 0;
  if (choosePF) {
    for (int samples : {0}) {   // no multisampling on the window itself: the 3D scene is anti-aliased in its own offscreen buffer (render.cpp), and a
                                // multisampled window on top of that only cost fill rate and memory
      int attrs[] = {WGL_DRAW_TO_WINDOW_ARB, 1, WGL_SUPPORT_OPENGL_ARB, 1, WGL_DOUBLE_BUFFER_ARB, 1, WGL_PIXEL_TYPE_ARB, WGL_TYPE_RGBA_ARB, WGL_COLOR_BITS_ARB, 32,
                     WGL_DEPTH_BITS_ARB, 24, WGL_STENCIL_BITS_ARB, 8, WGL_SAMPLE_BUFFERS_ARB, samples ? 1 : 0, WGL_SAMPLES_ARB, samples, 0};
      if (choosePF(dc, attrs, nullptr, 1, &pf, &n) && n > 0) break;
      pf = 0;
    }
  }
  if (!pf) pf = ChoosePixelFormat(dc, &pfd);
  PIXELFORMATDESCRIPTOR pd; DescribePixelFormat(dc, pf, sizeof(pd), &pd); SetPixelFormat(dc, pf, &pd);
  int ctxAttrs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
  HGLRC ctx = createCtx(dc, nullptr, ctxAttrs);
  if (!ctx) { MessageBoxA(nullptr, "Could not create an OpenGL 3.3 context. Please update your graphics driver.", "Lake Effect Regatta", MB_ICONERROR); return 1; }
  wglMakeCurrent(dc, ctx);
  if (!lfxgl::load()) { MessageBoxA(nullptr, "Missing OpenGL 3.3 functions. Please update your graphics driver.", "Lake Effect Regatta", MB_ICONERROR); return 1; }
  bool vsync = false; if (swapInt) { vsync = (tearCtl && swapInt(-1)) || swapInt(1); }
  glEnable(GL_MULTISAMPLE);
  { const char* r = (const char*)glGetString(GL_RENDERER); const char* v = (const char*)glGetString(GL_VERSION); Perf::info.renderer = r ? r : "?"; Perf::info.version = v ? v : "?"; Perf::info.vsync = vsync; }

  static Game game; g_game = &game;
  game.ui.S = dpiScale(g_hwnd);
  if (!game.init()) return 1;
  ShowWindow(g_hwnd, SW_SHOW);

  LARGE_INTEGER freq, last, now; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&last);
  double dtS = 1.0 / 60, drift = 0;   // frame pacing: see below
  while (g_running) {
    MSG msg;
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
    if (!g_running) break;
    QueryPerformanceCounter(&now);
    double dt = (double)(now.QuadPart - last.QuadPart) / freq.QuadPart; last = now;
    double raw = dt;
    dt = std::min(dt, 0.1);
    // Frame pacing. Under vsync frames are shown at even intervals, but the time measured between them wobbles by a
    // millisecond or two (scheduling, the compositor); stepping the world by the raw figure turns that into visible
    // micro-stutter. So while the frame time is steady the world advances by its running average; a real change of pace
    // (a hitch, a different refresh rate) is followed at once, and the small difference is paid back so no time is lost.
    if (std::fabs(dt - dtS) < 0.25 * dtS) { dtS += (dt - dtS) * 0.1; drift += dt - dtS; double pay = drift * 0.1; drift -= pay; dt = std::max(1e-4, dtS + pay); }
    else { dtS = dt; drift = 0; }
    RECT cr; GetClientRect(g_hwnd, &cr);
    int w = cr.right - cr.left, h = cr.bottom - cr.top;
    if (w > 0 && h > 0 && !IsIconic(g_hwnd)) {
      game.frame(dt, w, h, dpiScale(g_hwnd));
      SwapBuffers(dc);
      Perf::frameEnd(raw * 1000);
    } else Sleep(30);
    if (game.toggleFullscreen) { game.toggleFullscreen = false; toggleFullscreen(g_hwnd); }
    if (game.wantQuit) g_running = false;
  }
  Perf::writeLog(userPath("perf.log"));
  Audio::stop();
  wglMakeCurrent(nullptr, nullptr); wglDeleteContext(ctx); ReleaseDC(g_hwnd, dc); DestroyWindow(g_hwnd);
  return 0;
}
