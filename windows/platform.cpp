// Windows side of GRIDLOCK '02: window, OpenGL, keyboard, mouse, sound output and clock. See platform.h.
#define NOMINMAX
#define INITGUID
#include <windows.h>
#include <windowsx.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>

#include "platform.h"

#include <GL/wglext.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

// On laptops and PCs with two graphics chips these two ask the drivers for the fast one.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

#define X(type, name) type name;
GRIDLOCK_GL(X)
#undef X

void *mmap(void *, size_t n, int, int, int, long) { return VirtualAlloc(nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
int munmap(void *p, size_t) { return VirtualFree(p, 0, MEM_RELEASE) ? 0 : -1; }

namespace plat {
static std::wstring wide(const char *s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
  std::wstring w(n > 0 ? n - 1 : 0, 0);
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
  return w;
}
int rename(const char *from, const char *to) {
  return MoveFileExW(wide(from).c_str(), wide(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}

// ---- clock ----
double now() {
  static const double tick = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1. / f.QuadPart;
  }();
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart * tick;
}
void sleep(double s) {
  static const HANDLE timer = [] {
    HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, 2 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/, TIMER_ALL_ACCESS);
    return t ? t : CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
  }();
  if (s <= 0) return;
  LARGE_INTEGER due;
  due.QuadPart = -(LONGLONG)(s * 1e7);
  if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
    WaitForSingleObject(timer, INFINITE);
  else
    Sleep((DWORD)(s * 1000));
}

// ---- sound ----
// Shared mode; Windows converts to whatever the device runs at. When the device goes away or another one becomes the default, it is opened anew.
namespace {
std::thread speaker;
std::atomic<bool> speaking{false};

template <class T>
void drop(T *&p) {
  if (p) p->Release();
  p = nullptr;
}
struct Output {
  IMMDevice *dev = nullptr;
  IAudioClient *cl = nullptr;
  IAudioRenderClient *out = nullptr;
  HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  UINT32 size = 0;
  std::wstring id;
  ~Output() {
    close();
    CloseHandle(wake);
  }
  void close() {
    if (cl) cl->Stop();
    drop(out);
    drop(cl);
    drop(dev);
    id.clear();
  }
  static std::wstring nameOf(IMMDevice *d) {
    LPWSTR s = nullptr;
    std::wstring o;
    if (SUCCEEDED(d->GetId(&s)) && s) o = s;
    CoTaskMemFree(s);
    return o;
  }
  bool moved(IMMDeviceEnumerator *all) const {  // is something else the default by now?
    IMMDevice *d = nullptr;
    if (FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &d))) return false;
    const bool m = nameOf(d) != id;
    d->Release();
    return m;
  }
  bool open(IMMDeviceEnumerator *all, int rate) {
    close();
    if (FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return false;
    id = nameOf(dev);
    if (FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&cl))) return false;
    WAVEFORMATEX f = {};
    f.wFormatTag = 3;  // WAVE_FORMAT_IEEE_FLOAT
    f.nChannels = 2;
    f.nSamplesPerSec = (DWORD)rate;
    f.wBitsPerSample = 32;
    f.nBlockAlign = 8;
    f.nAvgBytesPerSec = f.nSamplesPerSec * 8;
    const DWORD fl = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | 0x80000000u /*AUTOCONVERTPCM*/ | 0x08000000u /*SRC_DEFAULT_QUALITY*/;
    return SUCCEEDED(cl->Initialize(AUDCLNT_SHAREMODE_SHARED, fl, 300000 /*30 ms*/, 0, &f, nullptr)) && SUCCEEDED(cl->SetEventHandle(wake)) &&
           SUCCEEDED(cl->GetBufferSize(&size)) && SUCCEEDED(cl->GetService(__uuidof(IAudioRenderClient), (void **)&out)) && SUCCEEDED(cl->Start());
  }
};
void speak(int rate, void (*fill)(void *, float *, float *, int), void *self) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  IMMDeviceEnumerator *all = nullptr;
  DWORD job = 0;
  const HANDLE pro = AvSetMmThreadCharacteristicsW(L"Games", &job);
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&all))) {
    Output o;
    std::vector<float> l, r;
    bool good = false;
    for (double check = now(); speaking;) {
      if (!good && !(good = o.open(all, rate))) {
        for (int i = 0; i < 20 && speaking; i++) Sleep(50);
        continue;
      }
      if (WaitForSingleObject(o.wake, 200) == WAIT_TIMEOUT || now() - check > 1) {
        check = now();
        if (o.moved(all)) {
          good = false;
          continue;
        }
      }
      UINT32 full = 0;
      BYTE *b = nullptr;
      if (FAILED(o.cl->GetCurrentPadding(&full))) {
        good = false;
        continue;
      }
      const UINT32 n = o.size - full;
      if (!n) continue;
      if (FAILED(o.out->GetBuffer(n, &b))) {
        good = false;
        continue;
      }
      l.resize(n);
      r.resize(n);
      fill(self, l.data(), r.data(), (int)n);
      for (UINT32 i = 0; i < n; i++) {
        ((float *)b)[i * 2] = l[i];
        ((float *)b)[i * 2 + 1] = r[i];
      }
      if (FAILED(o.out->ReleaseBuffer(n, 0))) good = false;
    }
  }
  drop(all);
  if (pro) AvRevertMmThreadCharacteristics(pro);
  CoUninitialize();
}
}  // namespace
bool audioStart(int rate, void (*fill)(void *, float *, float *, int), void *self) {
  audioStop();
  speaking = true;
  speaker = std::thread(speak, rate, fill, self);
  return true;
}
void audioStop() {
  speaking = false;
  if (speaker.joinable()) speaker.join();
}

// ---- window ----
namespace {
HWND win = nullptr;
HDC dc = nullptr;
HGLRC gl = nullptr;
HICON big = nullptr;
void (*tell)(void *, const Event &) = nullptr;
void *who = nullptr;
bool grabbed = false, wide_ = false;
POINT back = {};
WINDOWPLACEMENT place = {sizeof(WINDOWPLACEMENT)};
STICKYKEYS sticky = {sizeof(STICKYKEYS), 0};
bool stickyKnown = false;

void say(Ev t, int code = 0, bool on = false, float x = 0, float y = 0) {
  if (tell) tell(who, {t, code, on, x, y});
}
// Places of the keys: scan codes of a PC keyboard (from 0x80 on those with the E0 prefix) and the game's numbers for them.
const uint8_t PLACE[][2] = {
    {0x1E, 0},  {0x1F, 1},  {0x20, 2},  {0x21, 3},  {0x23, 4},  {0x22, 5},  {0x2C, 6},  {0x2D, 7},  {0x2E, 8},  {0x2F, 9},  {0x56, 10}, {0x30, 11},
    {0x10, 12}, {0x11, 13}, {0x12, 14}, {0x13, 15}, {0x15, 16}, {0x14, 17}, {0x02, 18}, {0x03, 19}, {0x04, 20}, {0x05, 21}, {0x07, 22}, {0x06, 23},
    {0x0D, 24}, {0x0A, 25}, {0x08, 26}, {0x0C, 27}, {0x09, 28}, {0x0B, 29}, {0x1B, 30}, {0x18, 31}, {0x16, 32}, {0x1A, 33}, {0x17, 34}, {0x19, 35},
    {0x1C, 36}, {0x26, 37}, {0x24, 38}, {0x28, 39}, {0x25, 40}, {0x27, 41}, {0x2B, 42}, {0x33, 43}, {0x35, 44}, {0x31, 45}, {0x32, 46}, {0x34, 47},
    {0x0F, 48}, {0x39, 49}, {0x29, 50}, {0x0E, 51}, {0x01, 53}, {0x9C, 76}, {0xCB, 123}, {0xCD, 124}, {0xD0, 125}, {0xC8, 126}};
int placeOf(LPARAM l) {
  const int sc = (int)(l >> 16 & 0x7F) | (l & (1 << 24) ? 0x80 : 0);
  for (auto &p : PLACE)
    if (p[0] == sc) return p[1];
  return -1;
}
// Shift is hit all the time in this game, and five times in a row would bring up the question about sticky keys. Only the shortcut rests, only while
// the game is in front, and not for someone who uses them.
void stickyRest(bool rest) {
  if (!stickyKnown) {
    stickyKnown = SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof sticky, &sticky, 0);
    if (!stickyKnown) return;
  }
  if (sticky.dwFlags & SKF_STICKYKEYSON) return;
  STICKYKEYS k = sticky;
  if (rest) k.dwFlags &= ~(DWORD)(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
  SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof k, &k, 0);
}
void hold() {  // keeps the hidden pointer in the middle of the window
  RECT r;
  GetClientRect(win, &r);
  POINT p = {r.right / 2, r.bottom / 2};
  ClientToScreen(win, &p);
  r = {p.x, p.y, p.x + 1, p.y + 1};
  ClipCursor(&r);
}
void mods() {
  say(EV_SHIFT, 0, GetKeyState(VK_SHIFT) < 0);
  say(EV_CTRL, 0, GetKeyState(VK_CONTROL) < 0 && !(GetKeyState(VK_RMENU) < 0));  // Alt Gr comes with a Ctrl nobody has pressed
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  const float x = (float)GET_X_LPARAM(l), y = (float)GET_Y_LPARAM(l);
  switch (m) {
    case WM_CLOSE:
      say(EV_CLOSE, 0, false);
      return 0;
    case WM_QUERYENDSESSION:
      return TRUE;
    case WM_ENDSESSION:
      if (w) say(EV_CLOSE, 1, false);
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
      ValidateRect(h, nullptr);
      return 0;
    case WM_SYSCOMMAND:
      if ((w & 0xFFF0) == SC_KEYMENU && l != ' ') return 0;  // Alt alone would freeze the game to wait for a menu it does not have
      if ((w & 0xFFF0) == SC_CLOSE && l == 0) {
        say(EV_CLOSE, 0, true);
        return 0;
      }
      if ((w & 0xFFF0) == SC_SCREENSAVE || (w & 0xFFF0) == SC_MONITORPOWER)
        if (GetForegroundWindow() == h) return 0;
      break;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN: {
      if (w == VK_F11 || (w == VK_RETURN && m == WM_SYSKEYDOWN)) {
        if (!(l & (1 << 30))) say(EV_FULL);
        return 0;
      }
      if (w == VK_SHIFT || w == VK_CONTROL || w == VK_MENU) {
        mods();
        break;
      }
      if (m == WM_SYSKEYDOWN && (w == VK_F4 || w == VK_SPACE || w == VK_TAB)) break;
      const int c = placeOf(l);
      if (c >= 0 && !(l & (1 << 30))) say(EV_KEY, c, true);
      return 0;
    }
    case WM_SYSKEYUP:
    case WM_KEYUP: {
      if (w == VK_SHIFT || w == VK_CONTROL || w == VK_MENU) {
        mods();
        break;
      }
      const int c = placeOf(l);
      if (c >= 0) say(EV_KEY, c, false);
      return 0;
    }
    case WM_CHAR:
    case WM_SYSCHAR:
      if (m == WM_SYSCHAR && w == ' ') break;
      return 0;  // the system would beep
    case WM_INPUT: {
      RAWINPUT r;
      UINT n = sizeof r;
      static LONG lx = 0, ly = 0;
      static bool known = false;
      if (grabbed && GetRawInputData((HRAWINPUT)l, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 && r.header.dwType == RIM_TYPEMOUSE) {
        LONG dx = r.data.mouse.lLastX, dy = r.data.mouse.lLastY;
        if (r.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) {  // remote desktops and pens report places
          const bool all = r.data.mouse.usFlags & MOUSE_VIRTUAL_DESKTOP;
          const LONG px = MulDiv(dx, GetSystemMetrics(all ? SM_CXVIRTUALSCREEN : SM_CXSCREEN), 65535),
                     py = MulDiv(dy, GetSystemMetrics(all ? SM_CYVIRTUALSCREEN : SM_CYSCREEN), 65535);
          dx = known ? px - lx : 0;
          dy = known ? py - ly : 0;
          lx = px;
          ly = py;
          known = true;
        }
        if (dx || dy) say(EV_TURN, 0, false, (float)dx, (float)dy);
      }
      break;
    }
    case WM_MOUSEMOVE:
      if (!grabbed) say(EV_POINT, 0, false, x, y);
      return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP: {
      if (w & (MK_LBUTTON | MK_RBUTTON))
        SetCapture(h);
      else
        ReleaseCapture();
      const bool left = m == WM_LBUTTONDOWN || m == WM_LBUTTONUP;
      say(left ? EV_LEFT : EV_RIGHT, 0, m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN, x, y);
      return 0;
    }
    case WM_MOUSEWHEEL:
      say(EV_WHEEL, 0, false, 0, (float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA);
      return 0;
    case WM_MOUSEACTIVATE:
      if (LOWORD(l) == HTCLIENT && GetForegroundWindow() != h) return MA_ACTIVATEANDEAT;  // a click that only brings the window back does nothing else
      break;
    case WM_SETCURSOR:
      if (LOWORD(l) == HTCLIENT) {
        SetCursor(grabbed ? nullptr : LoadCursor(nullptr, IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_SETFOCUS:
      stickyRest(true);
      return 0;
    case WM_KILLFOCUS:
      stickyRest(false);
      say(EV_AWAY);
      return 0;
    case WM_GETMINMAXINFO:
      ((MINMAXINFO *)l)->ptMinTrackSize = {640, 400};
      return 0;
    case WM_SIZE:
    case WM_MOVE:
    case WM_DISPLAYCHANGE:
      if (grabbed) hold();
      say(EV_PLACE);
      break;
    case WM_DPICHANGED: {
      const RECT *r = (const RECT *)l;
      if (!wide_) SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      say(EV_PLACE);
      return 0;
    }
    case WM_ENTERSIZEMOVE:
    case WM_ENTERMENULOOP:
      SetTimer(h, 1, 16, nullptr);  // until the button is let go the system does not come back to the game's own loop
      break;
    case WM_EXITSIZEMOVE:
    case WM_EXITMENULOOP:
      KillTimer(h, 1);
      break;
    case WM_TIMER:
      say(EV_TICK);
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

void *look(const char *n) {
  void *p = (void *)wglGetProcAddress(n);
  if (p == nullptr || p == (void *)1 || p == (void *)2 || p == (void *)3 || p == (void *)-1) p = (void *)GetProcAddress(GetModuleHandleW(L"opengl32.dll"), n);
  return p;
}
PFNWGLSWAPINTERVALEXTPROC swapInterval = nullptr;

// The functions that ask for a modern context can only be had from an old one, on a window of its own.
bool context() {
  PIXELFORMATDESCRIPTOR pf = {sizeof pf, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
  const HWND t = CreateWindowExW(0, L"Static", L"", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  const HDC td = GetDC(t);
  SetPixelFormat(td, ChoosePixelFormat(td, &pf), &pf);
  const HGLRC tg = wglCreateContext(td);
  wglMakeCurrent(td, tg);
  const auto choose = (PFNWGLCHOOSEPIXELFORMATARBPROC)look("wglChoosePixelFormatARB");
  const auto create = (PFNWGLCREATECONTEXTATTRIBSARBPROC)look("wglCreateContextAttribsARB");
  int f = 0;
  UINT n = 0;
  if (choose) {
    const int want[] = {WGL_DRAW_TO_WINDOW_ARB, 1, WGL_SUPPORT_OPENGL_ARB, 1,  WGL_DOUBLE_BUFFER_ARB, 1, WGL_ACCELERATION_ARB, WGL_FULL_ACCELERATION_ARB,
                        WGL_PIXEL_TYPE_ARB,     WGL_TYPE_RGBA_ARB, WGL_COLOR_BITS_ARB, 24, 0};
    if (!choose(dc, want, nullptr, 1, &f, &n)) n = 0;
  }
  if (!n) f = ChoosePixelFormat(dc, &pf);
  SetPixelFormat(dc, f, &pf);
  if (create) {
    const int a[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 4, WGL_CONTEXT_MINOR_VERSION_ARB, 1, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
    gl = create(dc, nullptr, a);
  }
  wglMakeCurrent(nullptr, nullptr);
  wglDeleteContext(tg);
  ReleaseDC(t, td);
  DestroyWindow(t);
  if (!gl || !wglMakeCurrent(dc, gl)) return false;
  bool all = true;
#define X(type, name) all &= (name = (type)look(#name)) != nullptr;
  GRIDLOCK_GL(X)
#undef X
  swapInterval = (PFNWGLSWAPINTERVALEXTPROC)look("wglSwapIntervalEXT");
  if (swapInterval) swapInterval(1);
  return all;
}
}  // namespace

void alert(const char *text) {
  if (grabbed) grab(false);
  MessageBoxW(nullptr, wide(text).c_str(), L"Gridlock '02", MB_OK | MB_ICONERROR);
}

bool open(const char *title, void (*on)(void *, const Event &), void *self) {
  tell = on;
  who = self;
  WNDCLASSEXW c = {sizeof c};
  c.style = CS_OWNDC;
  c.lpfnWndProc = proc;
  c.hInstance = GetModuleHandleW(nullptr);
  c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
  c.lpszClassName = L"Gridlock02";
  RegisterClassExW(&c);
  RECT a = {0, 0, 1280, 800};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &a, 0);
  const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
  const double k = GetDpiForSystem() / 96., aw = a.right - a.left, ah = a.bottom - a.top;
  double w = std::min(1440 * k, aw * .92), h = std::min(w * .5625, ah * .9);
  w = h / .5625;
  RECT r = {0, 0, (LONG)w, (LONG)h};
  AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForSystem());
  const int W = r.right - r.left, H = r.bottom - r.top;
  win = CreateWindowExW(0, c.lpszClassName, wide(title).c_str(), style, a.left + ((int)aw - W) / 2, a.top + ((int)ah - H) / 2, W, H, nullptr, nullptr, c.hInstance,
                        nullptr);
  if (!win) return false;
  dc = GetDC(win);
  if (!context()) return false;
  const RAWINPUTDEVICE mouse = {1, 2, 0, win};
  RegisterRawInputDevices(&mouse, 1, sizeof mouse);
  ShowWindow(win, SW_SHOW);
  SetForegroundWindow(win);
  SetFocus(win);
  return true;
}
void pump() {
  MSG m;
  while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
}
void swap() { SwapBuffers(dc); }
void hide() {
  if (win) ShowWindow(win, SW_HIDE);
}
void size(int &w, int &h) {
  RECT r = {};
  GetClientRect(win, &r);
  w = r.right;
  h = r.bottom;
}
double hz() {
  MONITORINFOEXW i = {};
  i.cbSize = sizeof i;
  DEVMODEW d = {};
  d.dmSize = sizeof d;
  if (!GetMonitorInfoW(MonitorFromWindow(win, MONITOR_DEFAULTTONEAREST), &i) || !EnumDisplaySettingsW(i.szDevice, ENUM_CURRENT_SETTINGS, &d)) return 0;
  const double f = d.dmDisplayFrequency;
  return f == 59 || f == 119 || f == 143 ? (f + 1) / 1.001 : f;  // 59.94 is reported as 59
}
bool active() { return GetForegroundWindow() == win; }
bool seen() { return IsWindowVisible(win) && !IsIconic(win); }
bool pointer(float &x, float &y) {
  POINT p;
  RECT r;
  if (!GetCursorPos(&p) || !ScreenToClient(win, &p) || !GetClientRect(win, &r)) return false;
  x = (float)p.x;
  y = (float)p.y;
  return PtInRect(&r, p);
}
void grab(bool on) {
  if (on == grabbed) return;
  grabbed = on;
  if (on) {
    GetCursorPos(&back);
    hold();
    SetCursor(nullptr);
  } else {
    ClipCursor(nullptr);
    SetCursorPos(back.x, back.y);
    SetCursor(LoadCursor(nullptr, IDC_ARROW));
  }
}
bool isFull() { return wide_; }
void full(bool on) {
  if (on == wide_ || IsIconic(win)) return;  // from the taskbar it would come back without its frame
  const DWORD st = (DWORD)GetWindowLongPtrW(win, GWL_STYLE);
  if (on) {
    MONITORINFO i = {sizeof i};
    if (!GetWindowPlacement(win, &place) || !GetMonitorInfoW(MonitorFromWindow(win, MONITOR_DEFAULTTONEAREST), &i)) return;
    wide_ = true;
    SetWindowLongPtrW(win, GWL_STYLE, st & ~(DWORD)WS_OVERLAPPEDWINDOW);
    SetWindowPos(win, HWND_TOP, i.rcMonitor.left, i.rcMonitor.top, i.rcMonitor.right - i.rcMonitor.left, i.rcMonitor.bottom - i.rcMonitor.top,
                 SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
  } else {
    wide_ = false;
    SetWindowLongPtrW(win, GWL_STYLE, st | WS_OVERLAPPEDWINDOW);
    SetWindowPlacement(win, &place);
    SetWindowPos(win, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
  }
}
void icon(const uint8_t *rgba, int n) {
  BITMAPV5HEADER h = {};
  h.bV5Size = sizeof h;
  h.bV5Width = n;
  h.bV5Height = -n;
  h.bV5Planes = 1;
  h.bV5BitCount = 32;
  h.bV5Compression = BI_BITFIELDS;
  h.bV5RedMask = 0xFF0000;
  h.bV5GreenMask = 0xFF00;
  h.bV5BlueMask = 0xFF;
  h.bV5AlphaMask = 0xFF000000;
  uint8_t *px = nullptr;
  const HBITMAP col = CreateDIBSection(nullptr, (BITMAPINFO *)&h, DIB_RGB_COLORS, (void **)&px, nullptr, 0), mask = CreateBitmap(n, n, 1, 1, nullptr);
  if (col && px) {
    for (int i = 0; i < n * n; i++) {  // premultiplied RGBA to plain BGRA
      const int a = rgba[i * 4 + 3];
      for (int c = 0; c < 3; c++) px[i * 4 + 2 - c] = (uint8_t)(a ? std::min(255, rgba[i * 4 + c] * 255 / a) : 0);
      px[i * 4 + 3] = (uint8_t)a;
    }
    ICONINFO i = {TRUE, 0, 0, mask, col};
    if ((big = CreateIconIndirect(&i))) {
      SendMessageW(win, WM_SETICON, ICON_BIG, (LPARAM)big);
      SendMessageW(win, WM_SETICON, ICON_SMALL, (LPARAM)big);
    }
  }
  DeleteObject(col);
  DeleteObject(mask);
}
char letter(int code) {
  for (auto &p : PLACE)
    if (p[1] == code) {
      const UINT v = MapVirtualKeyW(p[0] & 0x7F, MAPVK_VSC_TO_VK);
      return v >= 'A' && v <= 'Z' ? (char)v : 0;
    }
  return 0;
}
}  // namespace plat
