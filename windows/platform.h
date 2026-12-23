// Windows side of GRIDLOCK '02: what gridlock.cpp otherwise gets from macOS.
//
//   - the part of Core Graphics and Core Text it paints signs and lettering with
//   - the OpenGL 4.1 functions, looked up at start-up
//   - sound output, window, keyboard, mouse, clock
//
// Nothing here includes <windows.h>, whose names collide with the game's; that stays in platform.cpp.
#pragma once
#ifndef APIENTRY
#define APIENTRY __stdcall
#endif
#include <GL/glcorearb.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <string>

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif

// ---- OpenGL ------------------------------------------------------------------
#define GRIDLOCK_GL(X) \
  X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
  X(PFNGLATTACHSHADERPROC, glAttachShader) \
  X(PFNGLBEGINQUERYPROC, glBeginQuery) \
  X(PFNGLBINDBUFFERPROC, glBindBuffer) \
  X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) \
  X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
  X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
  X(PFNGLBINDTEXTUREPROC, glBindTexture) \
  X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
  X(PFNGLBLENDFUNCPROC, glBlendFunc) \
  X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate) \
  X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
  X(PFNGLBUFFERDATAPROC, glBufferData) \
  X(PFNGLCLEARPROC, glClear) \
  X(PFNGLCLEARCOLORPROC, glClearColor) \
  X(PFNGLCOMPILESHADERPROC, glCompileShader) \
  X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
  X(PFNGLCREATESHADERPROC, glCreateShader) \
  X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) \
  X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
  X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
  X(PFNGLDELETESHADERPROC, glDeleteShader) \
  X(PFNGLDELETETEXTURESPROC, glDeleteTextures) \
  X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
  X(PFNGLDEPTHFUNCPROC, glDepthFunc) \
  X(PFNGLDEPTHMASKPROC, glDepthMask) \
  X(PFNGLDISABLEPROC, glDisable) \
  X(PFNGLDRAWARRAYSPROC, glDrawArrays) \
  X(PFNGLDRAWBUFFERPROC, glDrawBuffer) \
  X(PFNGLDRAWELEMENTSPROC, glDrawElements) \
  X(PFNGLDRAWELEMENTSINSTANCEDPROC, glDrawElementsInstanced) \
  X(PFNGLENABLEPROC, glEnable) \
  X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
  X(PFNGLENDQUERYPROC, glEndQuery) \
  X(PFNGLFINISHPROC, glFinish) \
  X(PFNGLFLUSHPROC, glFlush) \
  X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
  X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
  X(PFNGLFRAMEBUFFERTEXTURELAYERPROC, glFramebufferTextureLayer) \
  X(PFNGLFRONTFACEPROC, glFrontFace) \
  X(PFNGLGENBUFFERSPROC, glGenBuffers) \
  X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
  X(PFNGLGENQUERIESPROC, glGenQueries) \
  X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
  X(PFNGLGENTEXTURESPROC, glGenTextures) \
  X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
  X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap) \
  X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
  X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
  X(PFNGLGETQUERYOBJECTIVPROC, glGetQueryObjectiv) \
  X(PFNGLGETQUERYOBJECTUI64VPROC, glGetQueryObjectui64v) \
  X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
  X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
  X(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex) \
  X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
  X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
  X(PFNGLMULTIDRAWARRAYSPROC, glMultiDrawArrays) \
  X(PFNGLPIXELSTOREIPROC, glPixelStorei) \
  X(PFNGLPOLYGONOFFSETPROC, glPolygonOffset) \
  X(PFNGLREADBUFFERPROC, glReadBuffer) \
  X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
  X(PFNGLSAMPLEMASKIPROC, glSampleMaski) \
  X(PFNGLSCISSORPROC, glScissor) \
  X(PFNGLSHADERSOURCEPROC, glShaderSource) \
  X(PFNGLTEXIMAGE2DPROC, glTexImage2D) \
  X(PFNGLTEXIMAGE2DMULTISAMPLEPROC, glTexImage2DMultisample) \
  X(PFNGLTEXIMAGE3DPROC, glTexImage3D) \
  X(PFNGLTEXPARAMETERFPROC, glTexParameterf) \
  X(PFNGLTEXPARAMETERIPROC, glTexParameteri) \
  X(PFNGLTEXSUBIMAGE2DPROC, glTexSubImage2D) \
  X(PFNGLTEXSUBIMAGE3DPROC, glTexSubImage3D) \
  X(PFNGLUNIFORM1FPROC, glUniform1f) \
  X(PFNGLUNIFORM1IPROC, glUniform1i) \
  X(PFNGLUNIFORM2FPROC, glUniform2f) \
  X(PFNGLUNIFORM3FPROC, glUniform3f) \
  X(PFNGLUNIFORM4FVPROC, glUniform4fv) \
  X(PFNGLUNIFORMBLOCKBINDINGPROC, glUniformBlockBinding) \
  X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv) \
  X(PFNGLUSEPROGRAMPROC, glUseProgram) \
  X(PFNGLVERTEXATTRIB1FPROC, glVertexAttrib1f) \
  X(PFNGLVERTEXATTRIB4FPROC, glVertexAttrib4f) \
  X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor) \
  X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
  X(PFNGLVIEWPORTPROC, glViewport)
#define X(type, name) extern type name;
GRIDLOCK_GL(X)
#undef X

// ---- Core Graphics -----------------------------------------------------------
typedef double CGFloat;
struct CGPoint {
  CGFloat x, y;
};
struct CGSize {
  CGFloat width, height;
};
struct CGRect {
  CGPoint origin;
  CGSize size;
};
static inline CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { return {{x, y}, {w, h}}; }
struct CGAffineTransform {
  CGFloat a, b, c, d, tx, ty;
};
static const CGAffineTransform CGAffineTransformIdentity = {1, 0, 0, 1, 0, 0};

typedef struct CGContext *CGContextRef;
typedef const struct CGColorSpace *CGColorSpaceRef;
enum { kCGImageAlphaNone = 0, kCGImageAlphaPremultipliedLast = 1 };
enum CGLineCap { kCGLineCapButt, kCGLineCapRound };
enum CGLineJoin { kCGLineJoinMiter, kCGLineJoinRound };
enum CGBlendMode { kCGBlendModeNormal = 0, kCGBlendModeClear = 16 };
enum CGTextDrawingMode { kCGTextFill = 0, kCGTextStroke = 1, kCGTextFillStroke = 2 };

CGColorSpaceRef CGColorSpaceCreateDeviceRGB();
CGColorSpaceRef CGColorSpaceCreateDeviceGray();
static inline void CGColorSpaceRelease(CGColorSpaceRef) {}
CGContextRef CGBitmapContextCreate(void *data, size_t w, size_t h, size_t bits, size_t stride, CGColorSpaceRef cs, uint32_t info);
void CGContextRelease(CGContextRef g);
void CGContextSaveGState(CGContextRef g);
void CGContextRestoreGState(CGContextRef g);
void CGContextTranslateCTM(CGContextRef g, CGFloat x, CGFloat y);
void CGContextScaleCTM(CGContextRef g, CGFloat x, CGFloat y);
void CGContextRotateCTM(CGContextRef g, CGFloat a);
void CGContextClipToRect(CGContextRef g, CGRect r);
void CGContextSetRGBFillColor(CGContextRef g, CGFloat r, CGFloat gr, CGFloat b, CGFloat a);
void CGContextSetRGBStrokeColor(CGContextRef g, CGFloat r, CGFloat gr, CGFloat b, CGFloat a);
void CGContextSetGrayFillColor(CGContextRef g, CGFloat v, CGFloat a);
void CGContextSetLineWidth(CGContextRef g, CGFloat w);
void CGContextSetLineCap(CGContextRef g, CGLineCap c);
void CGContextSetLineJoin(CGContextRef g, CGLineJoin j);
void CGContextSetBlendMode(CGContextRef g, CGBlendMode m);
void CGContextFillRect(CGContextRef g, CGRect r);
void CGContextClearRect(CGContextRef g, CGRect r);
void CGContextStrokeRect(CGContextRef g, CGRect r);
void CGContextFillEllipseInRect(CGContextRef g, CGRect r);
void CGContextStrokeEllipseInRect(CGContextRef g, CGRect r);
void CGContextMoveToPoint(CGContextRef g, CGFloat x, CGFloat y);
void CGContextAddLineToPoint(CGContextRef g, CGFloat x, CGFloat y);
void CGContextAddQuadCurveToPoint(CGContextRef g, CGFloat cx, CGFloat cy, CGFloat x, CGFloat y);
void CGContextClosePath(CGContextRef g);
void CGContextFillPath(CGContextRef g);
void CGContextStrokePath(CGContextRef g);
static inline void CGContextSetTextMatrix(CGContextRef, CGAffineTransform) {}  // only ever the identity
void CGContextSetTextDrawingMode(CGContextRef g, CGTextDrawingMode m);
void CGContextSetTextPosition(CGContextRef g, CGFloat x, CGFloat y);

// ---- Core Foundation and Core Text, as far as one line of text needs them -----
struct CFObject;
typedef const CFObject *CFTypeRef, *CFStringRef, *CFDictionaryRef, *CFAttributedStringRef, *CTLineRef, *CTFontRef;
typedef uint16_t UniChar, CGGlyph;
enum { kCFStringEncodingUTF8 = 1 };
enum { kCTFontOrientationHorizontal = 1 };
extern const CFStringRef kCTFontAttributeName, kCTForegroundColorFromContextAttributeName;
extern const CFTypeRef kCFBooleanTrue;
extern const int kCFTypeDictionaryKeyCallBacks, kCFTypeDictionaryValueCallBacks;
void CFRelease(CFTypeRef o);
CFStringRef CFStringCreateWithCString(const void *, const char *s, int encoding);
CFDictionaryRef CFDictionaryCreate(const void *, const void **keys, const void **values, long n, const void *, const void *);
CFAttributedStringRef CFAttributedStringCreate(const void *, CFStringRef s, CFDictionaryRef d);
CTFontRef CTFontCreateWithName(CFStringRef name, CGFloat size, const void *);
CGFloat CTFontGetCapHeight(CTFontRef f);
bool CTFontGetGlyphsForCharacters(CTFontRef f, const UniChar *c, CGGlyph *g, long n);
CGRect CTFontGetBoundingRectsForGlyphs(CTFontRef f, int, const CGGlyph *g, CGRect *r, long n);
double CTFontGetAdvancesForGlyphs(CTFontRef f, int, const CGGlyph *g, CGSize *a, long n);
void CTFontDrawGlyphs(CTFontRef f, const CGGlyph *g, const CGPoint *p, size_t n, CGContextRef c);
CTLineRef CTLineCreateWithAttributedString(CFAttributedStringRef s);
double CTLineGetTypographicBounds(CTLineRef l, CGFloat *, CGFloat *, CGFloat *);
void CTLineDraw(CTLineRef l, CGContextRef g);

// ---- files ---------------------------------------------------------------------
enum { PROT_READ = 1, PROT_WRITE = 2, MAP_ANON = 1, MAP_PRIVATE = 2 };
void *mmap(void *, size_t n, int, int, int, long);  // fresh zeroed pages only
int munmap(void *p, size_t);
static inline int mkdir(const char *p, int) { return ::mkdir(p); }
static inline int fsync(int f) { return _commit(f); }

// ---- sound, window, clock --------------------------------------------------------
typedef void *AudioUnit;
namespace plat {
int rename(const char *from, const char *to);  // takes the place of a file that is already there, as POSIX has it
void alert(const char *text);

// Calls `fill` from a thread of its own with two channels of float samples, also after the player has switched to another device.
bool audioStart(int rate, void (*fill)(void *self, float *l, float *r, int n), void *self);
void audioStop();

double now();
void sleep(double seconds);

// Key codes are the places of the keys as the game counts them (those of a Mac keyboard).
enum Ev { EV_KEY, EV_SHIFT, EV_CTRL, EV_LEFT, EV_RIGHT, EV_WHEEL, EV_TURN, EV_POINT, EV_AWAY, EV_PLACE, EV_CLOSE, EV_TICK, EV_FULL };
struct Event {
  Ev type;
  int code;     // EV_KEY
  bool on;      // down or up; EV_CLOSE: asked for with the keyboard
  float x, y;   // EV_TURN: mouse travel. Else the pointer, from the window's upper left corner, in pixels. EV_WHEEL: y notches
};
bool open(const char *title, void (*on)(void *self, const Event &e), void *self);  // the window with a current OpenGL 4.1 core context
void pump();
void swap();
void hide();
void size(int &w, int &h);
double hz();
bool active();
bool seen();
bool pointer(float &x, float &y);  // false when it is elsewhere
void grab(bool on);                // hides the pointer and reports its travel
void full(bool on);
bool isFull();
void icon(const uint8_t *rgba, int n);
char letter(int code);  // what is printed on the key, 0 when that is no letter
}  // namespace plat
