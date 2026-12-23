// GRIDLOCK '02 on Linux: window, OpenGL, keyboard, mouse, sound output and clock. See platform.h.
// The window is an X11 one, which works on X and, through XWayland, on Wayland. Every library is opened when the game starts.
#include "platform.h"

#include "keys.h"
#include "x11.h"

#include <dlfcn.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#define X(type, name) type name;
GRIDLOCK_GL(X)
#undef X
#define X(r, name, args) static r(*name) args = nullptr;
X11_FUNCTIONS(X) XRANDR_FUNCTIONS(X) GLX_FUNCTIONS(X)
#undef X

namespace plat {
std::string saveFolder() {
  const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
  if (x && *x == '/') return std::string(x) + "/GRIDLOCK 02";
  if (!h || *h != '/') {
    const passwd *w = getpwuid(getuid());
    h = w ? w->pw_dir : nullptr;
  }
  return h && *h == '/' ? std::string(h) + "/.local/share/GRIDLOCK 02" : "";
}
int rename(const char *from, const char *to) { return ::rename(from, to); }

// ---- clock ----
double now() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}
void sleep(double s) {
  if (s <= 0) return;
  const timespec t = {(time_t)s, (long)((s - floor(s)) * 1e9)};
  nanosleep(&t, nullptr);
}

// ---- sound ----
// PulseAudio, which PipeWire answers to as well, and moves the sound along when the player chooses another device. Where there is none, ALSA.
namespace {
std::thread speaker;
std::atomic<bool> speaking{false};

struct Output {
  struct Spec {
    int format;
    uint32_t rate;
    uint8_t channels;
  };
  struct Buffer {
    uint32_t maxlength, tlength, prebuf, minreq, fragsize;
  };
  void *(*paNew)(const char *, const char *, int, const char *, const char *, const Spec *, const void *, const Buffer *, int *) = nullptr;
  int (*paWrite)(void *, const void *, size_t, int *) = nullptr;
  void (*paFree)(void *) = nullptr;
  int (*alOpen)(void **, const char *, int, int) = nullptr;
  int (*alSet)(void *, int, int, unsigned, unsigned, int, unsigned) = nullptr;
  long (*alWrite)(void *, const void *, unsigned long) = nullptr;
  int (*alMend)(void *, int, int) = nullptr;
  int (*alClose)(void *) = nullptr;
  void *pulse = nullptr, *alsa = nullptr;

  template <class F>
  static bool get(void *lib, const char *name, F &f) {
    return lib && (f = (F)dlsym(lib, name));
  }
  bool load() {
    void *p = dlopen("libpulse-simple.so.0", RTLD_NOW), *a = dlopen("libasound.so.2", RTLD_NOW);
    if (!(get(p, "pa_simple_new", paNew) && get(p, "pa_simple_write", paWrite) && get(p, "pa_simple_free", paFree))) paNew = nullptr;
    if (!(get(a, "snd_pcm_open", alOpen) && get(a, "snd_pcm_set_params", alSet) && get(a, "snd_pcm_writei", alWrite) &&
          get(a, "snd_pcm_recover", alMend) && get(a, "snd_pcm_close", alClose)))
      alOpen = nullptr;
    return paNew || alOpen;
  }
  ~Output() { close(); }
  void close() {
    if (pulse) paFree(pulse);
    if (alsa) alClose(alsa);
    pulse = alsa = nullptr;
  }
  bool open(int rate) {
    close();
    if (paNew) {
      const Spec s = {5 /*PA_SAMPLE_FLOAT32LE*/, (uint32_t)rate, 2};
      const uint32_t any = ~0u, part = (uint32_t)rate / 100 * 8;  // 10 ms
      const Buffer b = {any, part * 4, any, part, any};
      pulse = paNew(nullptr, "Gridlock '02", 1 /*PA_STREAM_PLAYBACK*/, nullptr, "Game", &s, nullptr, &b, nullptr);
    }
    if (!pulse && alOpen && alOpen(&alsa, "default", 0 /*PLAYBACK*/, 0) < 0) alsa = nullptr;
    if (alsa && alSet(alsa, 14 /*FLOAT_LE*/, 3 /*RW_INTERLEAVED*/, 2, (unsigned)rate, 1, 40000 /*us*/) < 0) close();
    return pulse || alsa;
  }
  bool write(const float *s, int n) {  // waits until there is room
    if (pulse) return paWrite(pulse, s, (size_t)n * 8, nullptr) >= 0;
    while (n > 0) {
      const long k = alWrite(alsa, s, (unsigned long)n);
      if (k < 0) {
        if (alMend(alsa, (int)k, 1) < 0) return false;
        continue;
      }
      s += k * 2;
      n -= (int)k;
    }
    return true;
  }
};
void speak(int rate, void (*fill)(void *, float *, float *, int), void *self) {
  Output o;
  if (!o.load()) {
    fprintf(stderr, "gridlock: no sound, neither libpulse-simple.so.0 nor libasound.so.2 is installed.\n");
    return;
  }
  const int n = rate / 100;
  std::vector<float> l(n), r(n), both(n * 2);
  for (bool good = false; speaking;) {
    if (!good && !(good = o.open(rate))) {
      for (int i = 0; i < 40 && speaking; i++) sleep(.05);
      continue;
    }
    fill(self, l.data(), r.data(), n);
    for (int i = 0; i < n; i++) {
      both[i * 2] = l[i];
      both[i * 2 + 1] = r[i];
    }
    good = o.write(both.data(), n);
  }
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
Display *d = nullptr;
Window win = 0, root = 0;
GLXContext gl = nullptr;
Cursor none = 0;
bool randr = false;
void (*tell)(void *, const Event &) = nullptr;
void *who = nullptr;
volatile sig_atomic_t asked = 0;

int W = 1, H = 1;
bool grabbed = false, focus = false, mapped = false, hidden = false, wide_ = false, down[256] = {};
double since = 0, turned = 0;           // when the window came to the front; when the pointer at the edge last turned the view
int px = 0, py = 0, hx = -1, hy = -1;   // the pointer as last heard of, and where it has been put
int bx = 0, by = 0;                     // where it goes back to
Atom DELETE_, PROTOCOLS, STATE, FULL, HIDDEN;

// In a window that WSL shows on a Windows desktop the pointer cannot be held: Windows keeps moving it and reports places, which XWayland takes for travel
// as soon as it is put back to the middle, and the view spins. There it stays free, and turns the view further at the edges.
bool wsl() {
  static const bool is = getenv("WSL_DISTRO_NAME") || !access("/mnt/wslg", F_OK);
  return is;
}

// The memory of the graphics card, as WSL shows it, is filled at a crawl by the instruction with which the C library copies larger pieces: a picture
// takes 130 ms instead of 14. The library only listens when a program starts, so this one starts once more, before it has done anything.
void quickCopies() {
#ifdef __x86_64__
  const char *const KEY = "glibc.cpu.x86_rep_movsb_threshold", *old = getenv("GLIBC_TUNABLES");
  if (!wsl() || (old && strstr(old, KEY))) return;
  setenv("GLIBC_TUNABLES", ((old && *old ? std::string(old) + ":" : "") + KEY + "=2000000000").c_str(), 1);
  char *const args[] = {program_invocation_name, nullptr};
  execv("/proc/self/exe", args);
#endif
}

void say(Ev t, int code = 0, bool on = false, float x = 0, float y = 0) {
  if (tell) tell(who, {t, code, on, x, y});
}
int scanOf(unsigned keycode) {  // Linux counts the keys as a PC keyboard does, from 8, except those with the E0 prefix
  switch (keycode - 8) {
    case 96: return 0x9C;
    case 103: return 0xC8;
    case 105: return 0xCB;
    case 106: return 0xCD;
    case 108: return 0xD0;
  }
  return keycode >= 8 && keycode < 8 + 0x59 ? (int)keycode - 8 : -1;
}
enum { K_ENTER = 36, K_LCTRL = 37, K_LSHIFT = 50, K_RSHIFT = 62, K_LALT = 64, K_F11 = 95, K_RCTRL = 105 };

void state() {  // what the window manager says about the window
  Atom type = 0;
  int format = 0;
  unsigned long n = 0, rest = 0;
  unsigned char *p = nullptr;
  bool f = false, h = false;
  if (!XGetWindowProperty(d, win, STATE, 0, 64, 0, XA_ATOM, &type, &format, &n, &rest, &p) && p && format == 32)
    for (unsigned long i = 0; i < n; i++) {
      f |= ((Atom *)p)[i] == FULL;
      h |= ((Atom *)p)[i] == HIDDEN;
    }
  if (p) XFree(p);
  if (f != wide_) say(EV_PLACE);
  wide_ = f;
  hidden = h;
}
void middle() {
  if (px == W / 2 && py == H / 2) return;
  hx = W / 2;
  hy = H / 2;
  XWarpPointer(d, 0, win, 0, 0, 0, 0, hx, hy);
}
void moved(int x, int y) {
  if (!grabbed)
    say(EV_POINT, 0, false, (float)x, (float)y);
  else if (x != hx || y != hy)
    say(EV_TURN, 0, false, (float)(x - px), (float)(y - py));
  hx = hy = -1;
  px = x;
  py = y;
}
void edge() {  // see wsl()
  const double t = now(), dt = std::min(t - turned, .1);
  turned = t;
  const int m = std::max(8, W / 40), to = px < m ? -1 : px >= W - m ? 1 : 0;
  if (to) say(EV_TURN, 0, false, (float)(to * 700 * dt), 0);
}
void away() {
  focus = false;
  std::fill(std::begin(down), std::end(down), false);
  say(EV_AWAY);
}
void key(const XKeyEvent &e, bool on) {
  const unsigned k = e.keycode & 255;
  const bool again = on && down[k];
  down[k] = on;
  if (again) return;
  if (k == K_LSHIFT || k == K_RSHIFT) return say(EV_SHIFT, 0, down[K_LSHIFT] || down[K_RSHIFT]);
  if (k == K_LCTRL || k == K_RCTRL) return say(EV_CTRL, 0, down[K_LCTRL] || down[K_RCTRL]);
  if (k == K_F11 || (k == K_ENTER && e.state & 8)) {
    if (on) say(EV_FULL);
    return;
  }
  const int sc = scanOf(k);
  for (auto &p : PLACE)
    if (p[0] == sc) return say(EV_KEY, p[1], on);
}
void button(const XKeyEvent &e, bool on) {
  static bool eaten[4] = {};
  const unsigned b = e.keycode;
  const float x = (float)e.x, y = (float)e.y;
  if (b == 4 || b == 5) {
    if (on) say(EV_WHEEL, 0, false, 0, b == 4 ? 1.f : -1.f);
    return;
  }
  if (b != 1 && b != 3) return;
  if (on) eaten[b] = !focus || now() - since < .15;  // a click that only brings the window back does nothing else
  if (!eaten[b]) say(b == 1 ? EV_LEFT : EV_RIGHT, 0, on, x, y);
}
void event(XEvent &e) {
  switch (e.type) {
    case KeyPress:
    case KeyRelease:
      return key(e.xkey, e.type == KeyPress);
    case ButtonPress:
    case ButtonRelease:
      return button(e.xkey, e.type == ButtonPress);
    case MotionNotify:
    case LeaveNotify:
      if (e.type == MotionNotify || (grabbed && wsl())) moved(e.xkey.x, e.xkey.y);
      return;
    case FocusIn:
      if (e.xfocus.mode == NotifyGrab || e.xfocus.mode == NotifyUngrab || e.xfocus.detail >= NotifyPointer || focus) return;
      focus = true;
      since = now();
      return;
    case FocusOut:
      if (e.xfocus.mode != NotifyGrab && e.xfocus.mode != NotifyUngrab && e.xfocus.detail < NotifyPointer) away();
      return;
    case MapNotify:
    case UnmapNotify:
      mapped = e.type == MapNotify;
      return;
    case ConfigureNotify:
      W = e.xconfigure.width;
      H = e.xconfigure.height;
      say(EV_PLACE);
      return;
    case PropertyNotify:
      if (e.xproperty.atom == STATE) state();
      return;
    case MappingNotify:
      XRefreshKeyboardMapping(&e);
      return;
    case ClientMessage:
      if (e.xclient.message_type == PROTOCOLS && (Atom)e.xclient.l[0] == DELETE_) {
        // The window manager does not say whether it was the mouse; but that is with the game while the street is on, and Alt F4 has its Alt pressed.
        char keys[32] = {};
        XQueryKeymap(d, keys);
        say(EV_CLOSE, 0, (grabbed && !wsl()) || keys[K_LALT / 8] >> K_LALT % 8 & 1);
      }
      return;
  }
}

// The screen (x, y) lies on, in pixels, and its beat.
struct Screen {
  int x = 0, y = 0, w = 0, h = 0;
  double hz = 0;
};
Screen screenAt(int x, int y) {
  Screen o;
  if (XRRScreenResources *r = randr ? XRRGetScreenResourcesCurrent(d, root) : nullptr) {
    for (int i = 0; i < r->ncrtc; i++)
      if (XRRCrtcInfo *c = XRRGetCrtcInfo(d, r, r->crtcs[i])) {
        const bool here = x >= c->x && y >= c->y && x < c->x + (int)c->width && y < c->y + (int)c->height;
        if (c->mode && (here || !o.w)) {
          o = {c->x, c->y, (int)c->width, (int)c->height, 0};
          for (int k = 0; k < r->nmode; k++) {
            const XRRModeInfo &m = r->modes[k];
            if (m.id == c->mode && m.hTotal && m.vTotal) o.hz = (double)m.dotClock / ((double)m.hTotal * m.vTotal);
          }
        }
        XRRFreeCrtcInfo(c);
        if (here) break;
      }
    XRRFreeScreenResources(r);
  }
  if (!o.w) {
    o.w = XDisplayWidth(d, XDefaultScreen(d));
    o.h = XDisplayHeight(d, XDefaultScreen(d));
  }
  return o;
}

bool load() {
  void *x = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL), *g = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL), *r = dlopen("libXrandr.so.2", RTLD_NOW);
  if (!x || !g) {
    fprintf(stderr, "gridlock: %s\n", dlerror());
    return false;
  }
  const char *miss = nullptr;
  randr = r != nullptr;
#define X(t, name, args) \
  if (!(name = (t(*) args)dlsym(x, #name))) miss = #name;
  X11_FUNCTIONS(X)
#undef X
#define X(t, name, args) \
  if (!(name = (t(*) args)dlsym(g, #name))) miss = #name;
  GLX_FUNCTIONS(X)
#undef X
#define X(t, name, args) \
  if (r && !(name = (t(*) args)dlsym(r, #name))) randr = false;
  XRANDR_FUNCTIONS(X)
#undef X
  if (miss) fprintf(stderr, "gridlock: %s is missing in the X11 or OpenGL library\n", miss);
  return !miss;
}
void *look(const char *n) { return glXGetProcAddressARB((const unsigned char *)n); }

int quiet(Display *, XErrorEvent *) { return 0; }  // what goes wrong shows in the results
int lost(Display *) {                              // the session is over, and Xlib ends the program when this returns
  d = nullptr;
  say(EV_CLOSE, 1, false);
  return 0;
}
void ask(int) { asked = 1; }
}  // namespace

void alert(const char *text) {
  if (grabbed) grab(false);
  fprintf(stderr, "gridlock: %s\n", text);
  const char *const TOOLS[][7] = {{"zenity", "--error", "--no-markup", "--title=Gridlock '02", "--text", text, nullptr},
                                  {"kdialog", "--title", "Gridlock '02", "--error", text, nullptr, nullptr},
                                  {"xmessage", "-center", text, nullptr, nullptr, nullptr, nullptr}};
  for (auto &t : TOOLS) {
    pid_t p = 0;
    int st = 0;
    if (posix_spawnp(&p, t[0], nullptr, nullptr, (char *const *)t, environ)) continue;
    waitpid(p, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 127) return;
  }
}

static bool start(const char *title) {
  if (!(d = XOpenDisplay(nullptr))) {
    fprintf(stderr, "gridlock: there is no X display. On Wayland XWayland is needed.\n");
    return false;
  }
  XSetErrorHandler(quiet);
  XSetIOErrorHandler(lost);
  const int scr = XDefaultScreen(d);
  root = XRootWindow(d, scr);

  // of the formats on offer the first one without transparency, or a compositor would let the desktop shine through
  const int want[] = {GLX_X_RENDERABLE, 1, GLX_DRAWABLE_TYPE, 1, GLX_RENDER_TYPE, 1, GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8,
                      GLX_BLUE_SIZE, 8, GLX_DOUBLEBUFFER, 1, 0};
  int n = 0;
  GLXFBConfig *all = glXChooseFBConfig(d, scr, want, &n), use = nullptr;
  XVisualInfo *vis = nullptr;
  for (int i = 0; i < n; i++) {
    XVisualInfo *v = glXGetVisualFromFBConfig(d, all[i]);
    if (!v) continue;
    if (!vis || (v->depth == 24 && vis->depth != 24)) {
      if (vis) XFree(vis);
      vis = v;
      use = all[i];
    } else
      XFree(v);
  }
  if (all) XFree(all);
  if (!vis) return false;

  Window a, b;
  int rx = 0, ry = 0;
  unsigned mask;
  XQueryPointer(d, root, &a, &b, &rx, &ry, &px, &py, &mask);
  const Screen s = screenAt(rx, ry);
  const char *dpi = XGetDefault(d, "Xft", "dpi");
  const double k = dpi ? std::min(4., std::max(1., atof(dpi) / 96)) : 1, h = std::min(std::min(1440 * k, s.w * .92) * .5625, s.h * .85);
  H = (int)h;
  W = (int)(h / .5625);
  XSetWindowAttributes at = {};
  at.colormap = XCreateColormap(d, root, vis->visual, 0);
  at.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask | StructureNotifyMask |
                  FocusChangeMask | PropertyChangeMask;
  XSizeHints hint = {};
  hint.flags = 1 << 2 | 1 << 4;
  hint.x = s.x + (s.w - W) / 2;
  hint.y = s.y + (s.h - H) / 2;
  hint.min_width = 640;
  hint.min_height = 400;
  win = XCreateWindow(d, root, hint.x, hint.y, (unsigned)W, (unsigned)H, 0, vis->depth, 1 /*InputOutput*/, vis->visual,
                      CWBackPixel | CWBorderPixel | CWEventMask | CWColormap, &at);
  XFree(vis);
  if (!win) return false;
  XClassHint name = {"gridlock", "Gridlock"};
  XSetWMNormalHints(d, win, &hint);
  XSetClassHint(d, win, &name);
  XStoreName(d, win, title);
  DELETE_ = XInternAtom(d, "WM_DELETE_WINDOW", 0);
  PROTOCOLS = XInternAtom(d, "WM_PROTOCOLS", 0);
  STATE = XInternAtom(d, "_NET_WM_STATE", 0);
  FULL = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", 0);
  HIDDEN = XInternAtom(d, "_NET_WM_STATE_HIDDEN", 0);
  XSetWMProtocols(d, win, &DELETE_, 1);
  XkbSetDetectableAutoRepeat(d, 1, nullptr);
  const char empty[8] = {};
  XColor black = {};
  const Pixmap dot = XCreateBitmapFromData(d, win, empty, 8, 8);
  none = XCreatePixmapCursor(d, dot, dot, &black, &black, 0, 0);

  typedef GLXContext (*Create)(Display *, GLXFBConfig, GLXContext, int, const int *);
  if (const Create create = (Create)look("glXCreateContextAttribsARB")) {
    const int v[] = {GLX_CONTEXT_MAJOR_VERSION_ARB, 4, GLX_CONTEXT_MINOR_VERSION_ARB, 1, GLX_CONTEXT_PROFILE_MASK_ARB, 1 /*core*/, 0};
    gl = create(d, use, nullptr, 1, v);
  }
  if (!gl || !glXMakeCurrent(d, win, gl)) return false;
  bool good = true;
#define X(type, name) good &= (name = (type)look(#name)) != nullptr;
  GRIDLOCK_GL(X)
#undef X
  if (!good) return false;
  if (const auto every = (void (*)(Display *, XID, int))look("glXSwapIntervalEXT"))
    every(d, win, 1);
  else if (const auto each = (int (*)(unsigned))look("glXSwapIntervalMESA"))
    each(1);
  for (int sig : {SIGTERM, SIGINT, SIGHUP}) signal(sig, ask);  // a logout; the street is saved first
  XMapRaised(d, win);
  XFlush(d);
  return true;
}
bool open(const char *title, void (*on)(void *, const Event &), void *self) {
  tell = on;
  who = self;
  quickCopies();
  // In WSL Mesa draws with the processor unless it is told of the graphics card, and then takes the first of two, which is the slow one.
  const bool help = wsl() && !getenv("GALLIUM_DRIVER") && !access("/dev/dxg", F_OK);
  if (help) {
    setenv("GALLIUM_DRIVER", "d3d12", 1);
    if (!access("/usr/lib/wsl/lib/libnvidia-ml.so.1", F_OK)) setenv("MESA_D3D12_DEFAULT_ADAPTER_NAME", "NVIDIA", 0);
  }
  if (!load()) return false;
  if (start(title)) return true;
  if (!help) return false;
  unsetenv("GALLIUM_DRIVER");  // a Mesa that does not know that driver
  return start(title);
}
void pump() {
  if (asked) {
    asked = 0;
    say(EV_CLOSE, 0, false);
  }
  XEvent e;
  while (d && XPending(d)) {
    XNextEvent(d, &e);
    event(e);
  }
  if (d && grabbed) wsl() ? edge() : middle();
}
void swap() {
  if (d) glXSwapBuffers(d, win);
}
void hide() {
  if (!d || !win) return;
  XUnmapWindow(d, win);
  XSync(d, 0);
}
void size(int &w, int &h) {
  w = W;
  h = H;
}
double hz() {
  int x = 0, y = 0;
  Window c;
  XTranslateCoordinates(d, win, root, W / 2, H / 2, &x, &y, &c);
  return screenAt(x, y).hz;
}
bool active() { return focus; }
bool seen() { return mapped && !hidden; }
bool pointer(float &x, float &y) {
  Window a, b;
  int rx, ry, wx = -1, wy = -1;
  unsigned m;
  if (!d || !XQueryPointer(d, win, &a, &b, &rx, &ry, &wx, &wy, &m)) return false;
  x = (float)wx;
  y = (float)wy;
  return wx >= 0 && wy >= 0 && wx < W && wy < H;
}
void grab(bool on) {
  if (on == grabbed || !d) return;
  grabbed = on;
  if (on) {
    float x = (float)px, y = (float)py;
    pointer(x, y);
    bx = px = (int)x;
    by = py = (int)y;
    turned = now();
    XDefineCursor(d, win, none);
    if (wsl()) return;
    XGrabPointer(d, win, 1, (unsigned)(ButtonPressMask | ButtonReleaseMask | PointerMotionMask), 1, 1, win, none, 0);
    middle();
  } else {
    if (!wsl()) {
      hx = hy = -1;
      XWarpPointer(d, 0, win, 0, 0, 0, 0, px = bx, py = by);
      XUngrabPointer(d, 0);
    }
    XUndefineCursor(d, win);
  }
  XFlush(d);
}
bool isFull() { return wide_; }
void full(bool on) {
  if (!seen()) return;
  XEvent e = {};
  e.xclient.type = ClientMessage;
  e.xclient.window = win;
  e.xclient.message_type = STATE;
  e.xclient.format = 32;
  e.xclient.l[0] = on;
  e.xclient.l[1] = (long)FULL;
  e.xclient.l[3] = 1;  // from an application
  XSendEvent(d, root, 0, SubstructureNotifyMask | SubstructureRedirectMask, &e);
  XFlush(d);
}
void icon(const uint8_t *rgba, int n) {
  std::vector<long> v((size_t)n * n + 2);
  v[0] = v[1] = n;
  for (int i = 0; i < n * n; i++) {  // premultiplied RGBA to plain ARGB
    const unsigned a = rgba[i * 4 + 3];
    unsigned long c = a << 24;
    for (int k = 0; k < 3; k++) c |= (unsigned long)(a ? std::min(255u, rgba[i * 4 + k] * 255 / a) : 0) << (16 - 8 * k);
    v[i + 2] = (long)c;
  }
  XChangeProperty(d, win, XInternAtom(d, "_NET_WM_ICON", 0), XA_CARDINAL, 32, 0 /*replace*/, (const unsigned char *)v.data(), (int)v.size());
}
char letter(int code) {
  XkbStateRec s = {};
  XkbGetState(d, 0x100 /*the core keyboard*/, &s);
  for (auto &p : PLACE)
    if (p[1] == code && p[0] < 0x59) {
      const KeySym k = XkbKeycodeToKeysym(d, (unsigned char)(p[0] + 8), s.group, 0);
      return k >= 'a' && k <= 'z' ? (char)(k - 32) : k >= 'A' && k <= 'Z' ? (char)k : 0;
    }
  return 0;
}
}  // namespace plat
