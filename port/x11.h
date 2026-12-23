// The part of Xlib, XRandR and GLX that linux.cpp uses. The libraries are opened when the game starts, so that building it takes a compiler and nothing
// else. The layouts are those of the libraries' binary interface, which stays the same from version to version.
#pragma once

typedef struct _XDisplay Display;
typedef unsigned long XID, Window, Atom, Time, Cursor, Pixmap, Colormap, KeySym, Drawable;
typedef struct __GLXcontextRec *GLXContext;
typedef struct __GLXFBConfigRec *GLXFBConfig;

enum { KeyPress = 2, KeyRelease, ButtonPress, ButtonRelease, MotionNotify, EnterNotify, LeaveNotify, FocusIn, FocusOut, UnmapNotify = 18, MapNotify,
       ConfigureNotify = 22, PropertyNotify = 28, ClientMessage = 33, MappingNotify };
enum { NotifyGrab = 1, NotifyUngrab = 2, NotifyPointer = 5 };
const long KeyPressMask = 1, KeyReleaseMask = 2, ButtonPressMask = 4, ButtonReleaseMask = 8, LeaveWindowMask = 1 << 5, PointerMotionMask = 1 << 6,
           StructureNotifyMask = 1 << 17, SubstructureNotifyMask = 1 << 19, SubstructureRedirectMask = 1 << 20, FocusChangeMask = 1 << 21,
           PropertyChangeMask = 1 << 22;
const unsigned long CWBackPixel = 1 << 1, CWBorderPixel = 1 << 3, CWEventMask = 1 << 11, CWColormap = 1 << 13;
const Atom XA_ATOM = 4, XA_CARDINAL = 6;

struct XKeyEvent {  // XButtonEvent is the same with the button in the place of the keycode
  int type;
  unsigned long serial;
  int send_event;
  Display *display;
  Window window, root, subwindow;
  Time time;
  int x, y, x_root, y_root;
  unsigned state, keycode;
  int same_screen;
};
struct XFocusChangeEvent {
  int type;
  unsigned long serial;
  int send_event;
  Display *display;
  Window window;
  int mode, detail;
};
struct XConfigureEvent {
  int type;
  unsigned long serial;
  int send_event;
  Display *display;
  Window event, window;
  int x, y, width, height, border_width;
  Window above;
  int override_redirect;
};
struct XClientMessageEvent {
  int type;
  unsigned long serial;
  int send_event;
  Display *display;
  Window window;
  Atom message_type;
  int format;
  long l[5];
};
struct XPropertyEvent {
  int type;
  unsigned long serial;
  int send_event;
  Display *display;
  Window window;
  Atom atom;
  Time time;
  int state;
};
union XEvent {
  int type;
  XKeyEvent xkey;
  XFocusChangeEvent xfocus;
  XConfigureEvent xconfigure;
  XClientMessageEvent xclient;
  XPropertyEvent xproperty;
  long pad[24];
};
struct XErrorEvent;
struct XVisualInfo {
  void *visual;
  unsigned long visualid;
  int screen, depth, c_class;
  unsigned long red_mask, green_mask, blue_mask;
  int colormap_size, bits_per_rgb;
};
struct XSetWindowAttributes {
  Pixmap background_pixmap;
  unsigned long background_pixel;
  Pixmap border_pixmap;
  unsigned long border_pixel;
  int bit_gravity, win_gravity, backing_store;
  unsigned long backing_planes, backing_pixel;
  int save_under;
  long event_mask, do_not_propagate_mask;
  int override_redirect;
  Colormap colormap;
  Cursor cursor;
};
struct XSizeHints {
  long flags;  // 1 << 2: the position is the program's, 1 << 4: there is a smallest size
  int x, y, width, height, min_width, min_height, max_width, max_height, width_inc, height_inc, aspect[4], base_width, base_height, win_gravity;
};
struct XClassHint {
  const char *res_name, *res_class;
};
struct XColor {
  unsigned long pixel;
  unsigned short red, green, blue;
  char flags, pad;
};
struct XkbStateRec {
  unsigned char group, rest[31];
};

struct XRRModeInfo {
  XID id;
  unsigned width, height;
  unsigned long dotClock;
  unsigned hSyncStart, hSyncEnd, hTotal, hSkew, vSyncStart, vSyncEnd, vTotal;
  char *name;
  unsigned nameLength;
  unsigned long modeFlags;
};
struct XRRScreenResources {
  Time timestamp, configTimestamp;
  int ncrtc;
  XID *crtcs;
  int noutput;
  XID *outputs;
  int nmode;
  XRRModeInfo *modes;
};
struct XRRCrtcInfo {
  Time timestamp;
  int x, y;
  unsigned width, height;
  XID mode;
  unsigned short rotation;
  int noutput;
  XID *outputs;
  unsigned short rotations;
  int npossible;
  XID *possible;
};

enum { GLX_DOUBLEBUFFER = 5, GLX_RED_SIZE = 8, GLX_GREEN_SIZE, GLX_BLUE_SIZE, GLX_X_VISUAL_TYPE = 0x22, GLX_TRUE_COLOR = 0x8002, GLX_DRAWABLE_TYPE = 0x8010,
       GLX_RENDER_TYPE, GLX_X_RENDERABLE, GLX_CONTEXT_MAJOR_VERSION_ARB = 0x2091, GLX_CONTEXT_MINOR_VERSION_ARB, GLX_CONTEXT_PROFILE_MASK_ARB = 0x9126 };

#define X11_FUNCTIONS(X)                                                                                                                                \
  X(Display *, XOpenDisplay, (const char *))                                                                                                            \
  X(int, XDefaultScreen, (Display *))                                                                                                                   \
  X(Window, XRootWindow, (Display *, int))                                                                                                              \
  X(int, XDisplayWidth, (Display *, int))                                                                                                               \
  X(int, XDisplayHeight, (Display *, int))                                                                                                              \
  X(char *, XGetDefault, (Display *, const char *, const char *))                                                                                       \
  X(Atom, XInternAtom, (Display *, const char *, int))                                                                                                  \
  X(Colormap, XCreateColormap, (Display *, Window, void *, int))                                                                                        \
  X(Window, XCreateWindow, (Display *, Window, int, int, unsigned, unsigned, unsigned, int, unsigned, void *, unsigned long, XSetWindowAttributes *))   \
  X(int, XMapRaised, (Display *, Window))                                                                                                               \
  X(int, XUnmapWindow, (Display *, Window))                                                                                                             \
  X(int, XStoreName, (Display *, Window, const char *))                                                                                                 \
  X(int, XSetClassHint, (Display *, Window, XClassHint *))                                                                                              \
  X(void, XSetWMNormalHints, (Display *, Window, XSizeHints *))                                                                                         \
  X(int, XSetWMProtocols, (Display *, Window, Atom *, int))                                                                                             \
  X(int, XChangeProperty, (Display *, Window, Atom, Atom, int, int, const unsigned char *, int))                                                        \
  X(int, XGetWindowProperty, (Display *, Window, Atom, long, long, int, Atom, Atom *, int *, unsigned long *, unsigned long *, unsigned char **))       \
  X(int, XTranslateCoordinates, (Display *, Window, Window, int, int, int *, int *, Window *))                                                          \
  X(int, XSendEvent, (Display *, Window, int, long, XEvent *))                                                                                          \
  X(int, XPending, (Display *))                                                                                                                         \
  X(int, XNextEvent, (Display *, XEvent *))                                                                                                             \
  X(int, XRefreshKeyboardMapping, (XEvent *))                                                                                                           \
  X(int, XQueryPointer, (Display *, Window, Window *, Window *, int *, int *, int *, int *, unsigned *))                                                \
  X(int, XQueryKeymap, (Display *, char *))                                                                                                             \
  X(int, XWarpPointer, (Display *, Window, Window, int, int, unsigned, unsigned, int, int))                                                             \
  X(int, XGrabPointer, (Display *, Window, int, unsigned, int, int, Window, Cursor, Time))                                                              \
  X(int, XUngrabPointer, (Display *, Time))                                                                                                             \
  X(Pixmap, XCreateBitmapFromData, (Display *, Drawable, const char *, unsigned, unsigned))                                                             \
  X(Cursor, XCreatePixmapCursor, (Display *, Pixmap, Pixmap, XColor *, XColor *, unsigned, unsigned))                                                   \
  X(int, XDefineCursor, (Display *, Window, Cursor))                                                                                                    \
  X(int, XUndefineCursor, (Display *, Window))                                                                                                          \
  X(int, XFlush, (Display *))                                                                                                                           \
  X(int, XSync, (Display *, int))                                                                                                                       \
  X(int, XFree, (void *))                                                                                                                               \
  X(void *, XSetErrorHandler, (int (*)(Display *, XErrorEvent *)))                                                                                      \
  X(void *, XSetIOErrorHandler, (int (*)(Display *)))                                                                                                   \
  X(int, XkbSetDetectableAutoRepeat, (Display *, int, int *))                                                                                           \
  X(int, XkbGetState, (Display *, unsigned, XkbStateRec *))                                                                                             \
  X(KeySym, XkbKeycodeToKeysym, (Display *, unsigned char, int, int))

#define XRANDR_FUNCTIONS(X)                                                    \
  X(XRRScreenResources *, XRRGetScreenResourcesCurrent, (Display *, Window))   \
  X(void, XRRFreeScreenResources, (XRRScreenResources *))                      \
  X(XRRCrtcInfo *, XRRGetCrtcInfo, (Display *, XRRScreenResources *, XID))     \
  X(void, XRRFreeCrtcInfo, (XRRCrtcInfo *))

#define GLX_FUNCTIONS(X)                                                       \
  X(GLXFBConfig *, glXChooseFBConfig, (Display *, int, const int *, int *))    \
  X(XVisualInfo *, glXGetVisualFromFBConfig, (Display *, GLXFBConfig))         \
  X(int, glXMakeCurrent, (Display *, XID, GLXContext))                         \
  X(void, glXSwapBuffers, (Display *, XID))                                    \
  X(void *, glXGetProcAddressARB, (const unsigned char *))
