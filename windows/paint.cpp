// Windows side of GRIDLOCK '02: a small painter that stands in for Core Graphics and Core Text.
// Shapes are filled with the non-zero winding rule, eight sub-lines to a pixel row and exact coverage along them. Letters come from the installed
// fonts as outlines (GDI), scaled to the proportions of the Mac typeface they replace, so that everything laid out for those still fits.
#define NOMINMAX
#include <windows.h>

#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {
struct P2 {
  double x, y;
};
typedef std::vector<P2> Poly;
typedef std::vector<Poly> Polys;
const double PI = 3.14159265358979323846;

struct State {
  CGAffineTransform m;
  double x0, y0, x1, y1;  // clip, in pixels
  double fill[4] = {0, 0, 0, 1}, stroke[4] = {0, 0, 0, 1};
  double width = 1;
  CGLineCap cap = kCGLineCapButt;
  CGLineJoin join = kCGLineJoinMiter;
  CGBlendMode blend = kCGBlendModeNormal;
  CGTextDrawingMode mode = kCGTextFill;
};
}  // namespace

struct CGColorSpace {
  int n;
};
struct CGContext {
  uint8_t *px;
  int w, h, stride, n;  // n: bytes per pixel, 4 premultiplied RGBA or 1 grey
  State s;
  std::vector<State> kept;
  struct Sub {
    Poly p;
    bool closed = false;
  };
  std::vector<Sub> path;
  P2 text{0, 0};
};

namespace {
P2 at(const CGAffineTransform &m, P2 p) { return {m.a * p.x + m.c * p.y + m.tx, m.b * p.x + m.d * p.y + m.ty}; }
double grow(const CGAffineTransform &m) { return std::sqrt(std::fabs(m.a * m.d - m.b * m.c)); }

// ---- pixels ----
struct Ink {
  float c[4];  // premultiplied; one channel: value * alpha in c[0]
  float a;
  bool clear;
};
Ink inkOf(const CGContext *g, const double *c) {
  Ink k;
  k.clear = g->s.blend == kCGBlendModeClear;
  k.a = (float)std::min(1., std::max(0., c[3]));
  if (g->n == 1)
    k.c[0] = (float)(.299 * c[0] + .587 * c[1] + .114 * c[2]) * k.a * 255;
  else {
    for (int i = 0; i < 3; i++) k.c[i] = (float)std::min(1., std::max(0., c[i])) * k.a * 255;
    k.c[3] = k.a * 255;
  }
  return k;
}
inline void put(uint8_t *p, int n, const Ink &k, float cov) {
  if (k.clear) {
    for (int i = 0; i < n; i++) p[i] = (uint8_t)(p[i] * (1 - cov) + .5f);
    return;
  }
  const float keep = 1 - k.a * cov;
  for (int i = 0; i < n; i++) p[i] = (uint8_t)std::min(255.f, p[i] * keep + k.c[i] * cov + .5f);
}
inline double overlap(double a0, double a1, double b0, double b1) { return std::max(0., std::min(a1, b1) - std::max(a0, b0)); }

void fillBox(CGContext *g, double x0, double y0, double x1, double y1, const Ink &k) {  // upright, in pixels
  const State &s = g->s;
  x0 = std::max(x0, s.x0);
  y0 = std::max(y0, s.y0);
  x1 = std::min(x1, s.x1);
  y1 = std::min(y1, s.y1);
  if (!(x1 > x0 && y1 > y0)) return;
  const int a = (int)std::floor(x0), b = std::min(g->w, (int)std::ceil(x1)), c = (int)std::floor(y0), d = std::min(g->h, (int)std::ceil(y1));
  for (int y = c; y < d; y++) {
    const float v = (float)overlap(y, y + 1, y0, y1);
    uint8_t *p = g->px + (size_t)y * g->stride + (size_t)a * g->n;
    for (int x = a; x < b; x++, p += g->n) put(p, g->n, k, x > a && x < b - 1 ? v : v * (float)overlap(x, x + 1, x0, x1));
  }
}

void fillPolys(CGContext *g, const Polys &ps, const Ink &k) {  // in pixels
  const int SUB = 8;
  const State &s = g->s;
  double lx = 1e30, ly = 1e30, hx = -1e30, hy = -1e30;
  for (auto &p : ps)
    for (P2 q : p) {
      lx = std::min(lx, q.x);
      hx = std::max(hx, q.x);
      ly = std::min(ly, q.y);
      hy = std::max(hy, q.y);
    }
  lx = std::max(lx, s.x0);
  hx = std::min(hx, s.x1);
  ly = std::max(ly, s.y0);
  hy = std::min(hy, s.y1);
  if (!(hx > lx && hy > ly)) return;
  const int X0 = (int)std::floor(lx), X1 = std::min(g->w, (int)std::ceil(hx)), Y0 = (int)std::floor(ly), Y1 = std::min(g->h, (int)std::ceil(hy));
  const int W = X1 - X0, rows = (Y1 - Y0) * SUB;
  if (W <= 0 || rows <= 0) return;
  struct Hit {
    float x;
    int d;
  };
  // Crossings of every edge with every sub-line, sorted into the lines by counting first.
  std::vector<int> start(rows + 1, 0);
  auto walk = [&](auto &&f) {
    for (auto &p : ps)
      for (size_t i = 0; i < p.size(); i++) {
        P2 a = p[i], b = p[(i + 1) % p.size()];
        if (a.y == b.y) continue;
        int d = 1;
        if (a.y > b.y) {
          std::swap(a, b);
          d = -1;
        }
        const int r0 = std::max(0, (int)std::ceil((a.y - Y0) * SUB - .5)), r1 = std::min(rows, (int)std::ceil((b.y - Y0) * SUB - .5));
        const double t = (b.x - a.x) / (b.y - a.y);
        for (int r = r0; r < r1; r++) f(r, (float)(a.x + (Y0 + (r + .5) / SUB - a.y) * t - X0), d);
      }
  };
  walk([&](int r, float, int) { start[r + 1]++; });
  for (int r = 0; r < rows; r++) start[r + 1] += start[r];
  std::vector<Hit> hit(start[rows]);
  std::vector<int> fillAt(start.begin(), start.end() - 1);
  walk([&](int r, float x, int d) { hit[fillAt[r]++] = {x, d}; });
  std::vector<float> part(W + 2), run(W + 2);
  for (int y = 0; y < Y1 - Y0; y++) {
    if (start[y * SUB] == start[(y + 1) * SUB]) continue;
    std::fill(part.begin(), part.end(), 0.f);
    std::fill(run.begin(), run.end(), 0.f);
    for (int r = y * SUB; r < (y + 1) * SUB; r++) {
      if (const double yy = Y0 + (r + .5) / SUB; yy < s.y0 || yy > s.y1) continue;
      std::sort(hit.begin() + start[r], hit.begin() + start[r + 1], [](const Hit &a, const Hit &b) { return a.x < b.x; });
      int wind = 0;
      float from = 0;
      for (int i = start[r]; i < start[r + 1]; i++) {
        const int was = wind;
        wind += hit[i].d;
        if (!was) from = hit[i].x;
        if (wind || !was) continue;
        const float a = std::max(from, (float)(s.x0 - X0)), b = std::min(hit[i].x, (float)(s.x1 - X0));
        if (b <= a) continue;
        const int ia = std::min(W - 1, (int)a), ib = std::min(W - 1, (int)b);
        if (ia == ib)
          part[ia] += b - a;
        else {
          part[ia] += ia + 1 - a;
          part[ib] += b - ib;
          run[ia + 1] += 1;
          run[ib] -= 1;
        }
      }
    }
    float solid = 0;
    uint8_t *p = g->px + (size_t)(Y0 + y) * g->stride + (size_t)X0 * g->n;
    for (int x = 0; x < W; x++, p += g->n) {
      solid += run[x];
      const float c = std::min(1.f, (solid + part[x]) / SUB);
      if (c > .002f) put(p, g->n, k, c);
    }
  }
}

// ---- shapes in the drawing's own units ----
int segments(double radius) { return std::max(10, std::min(160, (int)std::ceil(PI / std::acos(1 - std::min(.5, .06 / std::max(radius, .06)))))); }
Poly oval(double cx, double cy, double rx, double ry, int n) {
  Poly p(n);
  for (int i = 0; i < n; i++) p[i] = {cx + rx * std::cos(2 * PI * i / n), cy + ry * std::sin(2 * PI * i / n)};
  return p;
}
Poly boxOf(CGRect r) {
  const double x = r.origin.x, y = r.origin.y, w = r.size.width, h = r.size.height;
  return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
}
Polys placed(const CGContext *g, Polys p) {
  for (auto &q : p)
    for (P2 &v : q) v = at(g->s.m, v);
  return p;
}
// The outline of a stroke as many small pieces that all turn the same way, so that together they count as one shape.
void stroke(CGContext *g, const std::vector<CGContext::Sub> &path) {
  const State &s = g->s;
  const double hw = s.width * .5;
  Polys out;
  auto add = [&](Poly p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); i++) {
      const P2 u = p[i], v = p[(i + 1) % p.size()];
      a += u.x * v.y - u.y * v.x;
    }
    if (a < 0) std::reverse(p.begin(), p.end());
    out.push_back(std::move(p));
  };
  const int round = segments(hw * grow(s.m));
  for (auto &sub : path) {
    Poly p;
    for (P2 q : sub.p)
      if (p.empty() || std::hypot(q.x - p.back().x, q.y - p.back().y) > 1e-7) p.push_back(q);
    const bool closed = sub.closed;
    if (closed)
      while (p.size() > 1 && std::hypot(p[0].x - p.back().x, p[0].y - p.back().y) < 1e-7) p.pop_back();
    const int n = (int)p.size(), m = closed ? n : n - 1;
    if (n < 2) continue;
    auto normal = [&](int i) {
      const P2 a = p[i % n], b = p[(i + 1) % n];
      const double l = std::hypot(b.x - a.x, b.y - a.y);
      return P2{-(b.y - a.y) / l * hw, (b.x - a.x) / l * hw};
    };
    for (int i = 0; i < m; i++) {
      const P2 a = p[i], b = p[(i + 1) % n], q = normal(i);
      add({{a.x + q.x, a.y + q.y}, {b.x + q.x, b.y + q.y}, {b.x - q.x, b.y - q.y}, {a.x - q.x, a.y - q.y}});
      if (i + 1 == m && !closed) break;
      const P2 r = normal((i + 1) % n);
      const double cr = q.x * r.y - q.y * r.x, dt = q.x * r.x + q.y * r.y, side = cr > 0 ? -1 : 1;  // the gap opens on the outer side
      if (s.join == kCGLineJoinRound && dt < .97 * hw * hw)
        add(oval(b.x, b.y, hw, hw, round));
      else {
        const P2 u{b.x + q.x * side, b.y + q.y * side}, v{b.x + r.x * side, b.y + r.y * side};
        const double k = hw * hw + dt;  // the corner of a mitre lies at (q + r) * hw^2 / (hw^2 + q.r)
        if (s.join == kCGLineJoinMiter && k > .02 * hw * hw)
          add({b, u, {b.x + side * (q.x + r.x) * hw * hw / k, b.y + side * (q.y + r.y) * hw * hw / k}, v});
        else
          add({b, u, v});
      }
    }
    if (!closed && s.cap == kCGLineCapRound) {
      add(oval(p[0].x, p[0].y, hw, hw, round));
      add(oval(p[n - 1].x, p[n - 1].y, hw, hw, round));
    }
  }
  out = placed(g, std::move(out));
  fillPolys(g, out, inkOf(g, s.stroke));
}
void fillShape(CGContext *g, Polys p) { fillPolys(g, placed(g, std::move(p)), inkOf(g, g->s.fill)); }

// ---- letters ----
struct Glyph {
  Polys out;  // in units of the type size
  double adv = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
struct Stand {
  const char *mac;
  double cap, wide;  // height of the capitals and mean width of A-Z in the Mac typeface, as shares of the type size
  double small;      // small capitals in place of lower case: their size, or 0
  struct {
    const wchar_t *name;
    int weight;
  } font[6];
};
// Typefaces to look for, best first. The last ones come with every Windows since 8.1 or so.
const Stand STANDS[] = {
    {"HelveticaNeue-CondensedBlack",
     .72,
     .54,
     0,
     {{L"Swis721 BlkCn BT", 400}, {L"Helvetica Neue Condensed Black", 900}, {L"Franklin Gothic Demi Cond", 400}, {L"Bahnschrift Condensed", 700}, {L"Impact", 400}}},
    {"HelveticaNeue-CondensedBold", .72, .52, 0, {{L"Swis721 Cn BT", 700}, {L"Arial Narrow", 700}, {L"Bahnschrift Condensed", 700}, {L"Arial", 700}}},
    {"Helvetica-Bold", .72, .688, 0, {{L"Arial", 700}}},
    {"MarkerFelt-Wide", .75, .60, 0, {{L"Marker Felt", 700}, {L"Comic Sans MS", 700}, {L"Segoe Print", 700}, {L"Arial", 700}}},
    {"Impact", .791, .509, 0, {{L"Impact", 400}, {L"Arial Black", 400}, {L"Arial", 700}}},
    {"Futura-CondensedExtraBold", .755, .53, 0, {{L"Futura XBlkCn BT", 400}, {L"Tw Cen MT Condensed Extra Bold", 400}, {L"Swis721 BlkCn BT", 400}, {L"Bahnschrift Condensed", 700}, {L"Impact", 400}}},
    {"Copperplate-Bold", .60, .66, .80, {{L"Copperplate Gothic Bold", 400}, {L"Cambria", 700}, {L"Georgia", 700}, {L"Times New Roman", 700}}},
    {"BrushScriptMT", .63, .60, 0, {{L"Brush Script MT", 400}, {L"CommercialScript BT", 400}, {L"Segoe Script", 700}, {L"Comic Sans MS", 700}}},
    {"Rockwell-Bold", .68, .72, 0, {{L"Rockwell", 700}, {L"Sitka Heading", 700}, {L"Georgia", 700}, {L"Cambria", 700}}},
    {"Chalkduster", .74, .78, 0, {{L"Chalkduster", 400}, {L"Segoe Print", 700}, {L"Comic Sans MS", 700}}},
    {"Menlo-Bold", .729, .602, 0, {{L"Menlo", 700}, {L"DejaVu Sans Mono", 700}, {L"Cascadia Mono", 700}, {L"Consolas", 700}, {L"Lucida Console", 700}}},
    {"DINCondensed-Bold", .712, .412, 0, {{L"DIN Condensed", 700}, {L"Bahnschrift Condensed", 700}, {L"Arial Narrow", 700}, {L"Impact", 400}}},
};

struct Face {
  static const int EM = 2048;
  HFONT font = nullptr;
  double sx = 1. / EM, sy = 1. / EM, cap = .7, small = 0;
  std::unordered_map<int, Glyph> got;
};
std::mutex faceLock;  // one at a time may ask GDI; what has been read stays

HDC paper() {
  static HDC dc = CreateCompatibleDC(nullptr);
  return dc;
}
const MAT2 UPRIGHT = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
double fx(const FIXED &f) { return f.value + f.fract / 65536.; }

const Glyph &glyph(Face &f, int c) {
  auto it = f.got.find(c);
  if (it != f.got.end()) return it->second;
  Glyph &o = f.got[c];
  double k = 1;
  if (f.small > 0 && c >= 'a' && c <= 'z') {
    k = f.small;
    c -= 32;
  }
  const double sx = f.sx * k, sy = f.sy * k;
  const HGDIOBJ old = SelectObject(paper(), f.font);
  GLYPHMETRICS gm = {};
  if (GetGlyphOutlineW(paper(), (UINT)c, GGO_METRICS | GGO_UNHINTED, &gm, 0, nullptr, &UPRIGHT) != GDI_ERROR) o.adv = gm.gmCellIncX * sx;
  const DWORD n = GetGlyphOutlineW(paper(), (UINT)c, GGO_NATIVE | GGO_UNHINTED, &gm, 0, nullptr, &UPRIGHT);
  if (n != GDI_ERROR && n > 0) {
    std::vector<DWORD> raw(n / 4 + 1);
    char *b = (char *)raw.data();
    if (GetGlyphOutlineW(paper(), (UINT)c, GGO_NATIVE | GGO_UNHINTED, &gm, n, b, &UPRIGHT) != GDI_ERROR)
      for (DWORD a = 0; a + sizeof(TTPOLYGONHEADER) <= n;) {
        const TTPOLYGONHEADER *h = (const TTPOLYGONHEADER *)(b + a);
        Poly p;
        P2 q{fx(h->pfxStart.x), fx(h->pfxStart.y)};
        p.push_back(q);
        for (DWORD e = a + sizeof *h; e < a + h->cb;) {
          const TTPOLYCURVE *v = (const TTPOLYCURVE *)(b + e);
          if (v->wType == TT_PRIM_LINE)
            for (int i = 0; i < v->cpfx; i++) p.push_back(q = {fx(v->apfx[i].x), fx(v->apfx[i].y)});
          else if (v->wType == TT_PRIM_QSPLINE)
            for (int i = 0; i + 1 < v->cpfx; i++) {
              const P2 m{fx(v->apfx[i].x), fx(v->apfx[i].y)};
              P2 z{fx(v->apfx[i + 1].x), fx(v->apfx[i + 1].y)};
              if (i + 2 < v->cpfx) z = {(m.x + z.x) / 2, (m.y + z.y) / 2};
              for (int t = 1; t <= 8; t++) {
                const double u = t / 8., w = 1 - u;
                p.push_back({w * w * q.x + 2 * w * u * m.x + u * u * z.x, w * w * q.y + 2 * w * u * m.y + u * u * z.y});
              }
              q = z;
            }
          e += sizeof(TTPOLYCURVE) + (v->cpfx - 1) * sizeof(POINTFX);
        }
        a += h->cb;
        for (P2 &w : p) w = {w.x * sx, w.y * sy};
        o.out.push_back(std::move(p));
      }
  }
  SelectObject(paper(), old);
  if (!o.out.empty()) {
    o.x0 = o.y0 = 1e30;
    o.x1 = o.y1 = -1e30;
    for (auto &p : o.out)
      for (P2 q : p) {
        o.x0 = std::min(o.x0, q.x);
        o.x1 = std::max(o.x1, q.x);
        o.y0 = std::min(o.y0, q.y);
        o.y1 = std::max(o.y1, q.y);
      }
  }
  return o;
}

Face *face(const std::string &name) {  // under the lock
  static std::unordered_map<std::string, std::unique_ptr<Face>> all;
  auto &f = all[name];
  if (f) return f.get();
  f.reset(new Face);
  const Stand *s = &STANDS[2];
  for (auto &q : STANDS)
    if (name == q.mac) s = &q;
  for (auto &q : s->font) {
    if (!q.name) break;
    if (f->font) DeleteObject(f->font);
    f->font = CreateFontW(-Face::EM, 0, 0, 0, q.weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, 0, q.name);
    const HGDIOBJ old = SelectObject(paper(), f->font);
    wchar_t is[LF_FACESIZE] = {};
    GetTextFaceW(paper(), LF_FACESIZE, is);
    SelectObject(paper(), old);
    if (!lstrcmpiW(is, q.name)) break;  // else GDI has put something of its own in its place
  }
  double wide = 0;
  for (int c = 'A'; c <= 'Z'; c++) wide += glyph(*f, c).adv / 26;
  const double cap = glyph(*f, 'H').y1;
  if (wide > 0 && cap > 0) {
    f->sx *= s->wide / wide;
    f->sy *= s->cap / cap;
  }
  f->cap = s->cap;
  f->small = s->small;
  f->got.clear();
  return f.get();
}
}  // namespace

// ---- Core Foundation and Core Text ----
struct CFObject {
  std::string s;
  Face *f = nullptr;
  double size = 0;
  bool fixed = false;
};
static const CFObject FONT_KEY{"font", nullptr, 0, true}, COLOUR_KEY{"colour", nullptr, 0, true}, YES{"yes", nullptr, 0, true};
const CFStringRef kCTFontAttributeName = &FONT_KEY, kCTForegroundColorFromContextAttributeName = &COLOUR_KEY;
const CFTypeRef kCFBooleanTrue = &YES;
const int kCFTypeDictionaryKeyCallBacks = 0, kCFTypeDictionaryValueCallBacks = 0;

void CFRelease(CFTypeRef o) {
  if (o && !o->fixed) delete o;
}
CFStringRef CFStringCreateWithCString(const void *, const char *s, int) { return new CFObject{s}; }
CFDictionaryRef CFDictionaryCreate(const void *, const void **keys, const void **values, long n, const void *, const void *) {
  CFObject *d = new CFObject;
  for (long i = 0; i < n; i++)
    if (keys[i] == &FONT_KEY) *d = *(const CFObject *)values[i];
  return d;
}
CFAttributedStringRef CFAttributedStringCreate(const void *, CFStringRef s, CFDictionaryRef d) { return new CFObject{s->s, d->f, d->size}; }
CTLineRef CTLineCreateWithAttributedString(CFAttributedStringRef s) { return new CFObject{s->s, s->f, s->size}; }
CTFontRef CTFontCreateWithName(CFStringRef name, CGFloat size, const void *) {
  std::lock_guard<std::mutex> l(faceLock);
  return new CFObject{name->s, face(name->s), size};
}
CGFloat CTFontGetCapHeight(CTFontRef f) { return f->f->cap * f->size; }
bool CTFontGetGlyphsForCharacters(CTFontRef, const UniChar *c, CGGlyph *g, long n) {
  for (long i = 0; i < n; i++) g[i] = c[i];
  return true;
}
CGRect CTFontGetBoundingRectsForGlyphs(CTFontRef f, int, const CGGlyph *g, CGRect *r, long n) {
  std::lock_guard<std::mutex> l(faceLock);
  CGRect o = {};
  for (long i = 0; i < n; i++) {
    const Glyph &q = glyph(*f->f, g[i]);
    o = CGRectMake(q.x0 * f->size, q.y0 * f->size, (q.x1 - q.x0) * f->size, (q.y1 - q.y0) * f->size);
    if (r) r[i] = o;
  }
  return o;
}
double CTFontGetAdvancesForGlyphs(CTFontRef f, int, const CGGlyph *g, CGSize *a, long n) {
  std::lock_guard<std::mutex> l(faceLock);
  double sum = 0;
  for (long i = 0; i < n; i++) {
    const double v = glyph(*f->f, g[i]).adv * f->size;
    if (a) a[i] = {v, 0};
    sum += v;
  }
  return sum;
}
static void letters(CGContextRef g, Polys p) {
  if (g->s.mode != kCGTextStroke) fillShape(g, p);
  if (g->s.mode == kCGTextFill) return;
  std::vector<CGContext::Sub> q;
  for (auto &v : p) q.push_back({std::move(v), true});
  stroke(g, q);
}
static double append(const CFObject *f, int c, double x, double y, Polys &out) {
  std::lock_guard<std::mutex> l(faceLock);
  const Glyph &q = glyph(*f->f, c);
  for (Poly p : q.out) {
    for (P2 &v : p) v = {x + v.x * f->size, y + v.y * f->size};
    out.push_back(std::move(p));
  }
  return q.adv * f->size;
}
void CTFontDrawGlyphs(CTFontRef f, const CGGlyph *g, const CGPoint *p, size_t n, CGContextRef c) {
  Polys out;
  for (size_t i = 0; i < n; i++) append(f, g[i], p[i].x, p[i].y, out);
  letters(c, std::move(out));
}
double CTLineGetTypographicBounds(CTLineRef l, CGFloat *, CGFloat *, CGFloat *) {
  std::lock_guard<std::mutex> k(faceLock);
  double w = 0;
  for (char c : l->s) w += glyph(*l->f, (uint8_t)c).adv * l->size;
  return w;
}
void CTLineDraw(CTLineRef l, CGContextRef g) {
  Polys out;
  double x = g->text.x;
  for (char c : l->s) x += append(l, (uint8_t)c, x, g->text.y, out);
  g->text.x = x;
  letters(g, std::move(out));
}

// ---- Core Graphics ----
CGColorSpaceRef CGColorSpaceCreateDeviceRGB() {
  static const CGColorSpace c{4};
  return &c;
}
CGColorSpaceRef CGColorSpaceCreateDeviceGray() {
  static const CGColorSpace c{1};
  return &c;
}
CGContextRef CGBitmapContextCreate(void *data, size_t w, size_t h, size_t, size_t stride, CGColorSpaceRef cs, uint32_t) {
  if (!data) return nullptr;
  CGContext *g = new CGContext;
  g->px = (uint8_t *)data;
  g->w = (int)w;
  g->h = (int)h;
  g->stride = (int)stride;
  g->n = cs->n;
  g->s.m = {1, 0, 0, -1, 0, (double)h};  // y points up, the first row in memory is the top one
  g->s.x0 = g->s.y0 = 0;
  g->s.x1 = (double)w;
  g->s.y1 = (double)h;
  return g;
}
void CGContextRelease(CGContextRef g) { delete g; }
void CGContextSaveGState(CGContextRef g) { g->kept.push_back(g->s); }
void CGContextRestoreGState(CGContextRef g) {
  if (g->kept.empty()) return;
  g->s = g->kept.back();
  g->kept.pop_back();
}
void CGContextTranslateCTM(CGContextRef g, CGFloat x, CGFloat y) {
  auto &m = g->s.m;
  m.tx += m.a * x + m.c * y;
  m.ty += m.b * x + m.d * y;
}
void CGContextScaleCTM(CGContextRef g, CGFloat x, CGFloat y) {
  auto &m = g->s.m;
  m.a *= x;
  m.b *= x;
  m.c *= y;
  m.d *= y;
}
void CGContextRotateCTM(CGContextRef g, CGFloat t) {
  auto &m = g->s.m;
  const double c = std::cos(t), s = std::sin(t);
  m = {m.a * c + m.c * s, m.b * c + m.d * s, m.c * c - m.a * s, m.d * c - m.b * s, m.tx, m.ty};
}
static void bounds(const CGContext *g, CGRect r, double *o) {
  o[0] = o[1] = 1e30;
  o[2] = o[3] = -1e30;
  for (P2 q : boxOf(r)) {
    q = at(g->s.m, q);
    o[0] = std::min(o[0], q.x);
    o[1] = std::min(o[1], q.y);
    o[2] = std::max(o[2], q.x);
    o[3] = std::max(o[3], q.y);
  }
}
void CGContextClipToRect(CGContextRef g, CGRect r) {
  double b[4];
  bounds(g, r, b);
  State &s = g->s;
  s.x0 = std::max(s.x0, b[0]);
  s.y0 = std::max(s.y0, b[1]);
  s.x1 = std::min(s.x1, b[2]);
  s.y1 = std::min(s.y1, b[3]);
}
static void colour(double *c, double r, double g, double b, double a) {
  c[0] = r;
  c[1] = g;
  c[2] = b;
  c[3] = a;
}
void CGContextSetRGBFillColor(CGContextRef g, CGFloat r, CGFloat gr, CGFloat b, CGFloat a) { colour(g->s.fill, r, gr, b, a); }
void CGContextSetRGBStrokeColor(CGContextRef g, CGFloat r, CGFloat gr, CGFloat b, CGFloat a) { colour(g->s.stroke, r, gr, b, a); }
void CGContextSetGrayFillColor(CGContextRef g, CGFloat v, CGFloat a) { colour(g->s.fill, v, v, v, a); }
void CGContextSetLineWidth(CGContextRef g, CGFloat w) { g->s.width = w; }
void CGContextSetLineCap(CGContextRef g, CGLineCap c) { g->s.cap = c; }
void CGContextSetLineJoin(CGContextRef g, CGLineJoin j) { g->s.join = j; }
void CGContextSetBlendMode(CGContextRef g, CGBlendMode m) { g->s.blend = m; }
void CGContextSetTextDrawingMode(CGContextRef g, CGTextDrawingMode m) { g->s.mode = m; }
void CGContextSetTextPosition(CGContextRef g, CGFloat x, CGFloat y) { g->text = {x, y}; }
static void rect(CGContextRef g, CGRect r, const Ink &k) {
  const auto &m = g->s.m;
  if (m.b == 0 && m.c == 0) {
    double b[4];
    bounds(g, r, b);
    fillBox(g, b[0], b[1], b[2], b[3], k);
  } else
    fillPolys(g, placed(g, {boxOf(r)}), k);
}
void CGContextFillRect(CGContextRef g, CGRect r) { rect(g, r, inkOf(g, g->s.fill)); }
void CGContextClearRect(CGContextRef g, CGRect r) {
  Ink k = {};
  k.clear = true;
  rect(g, r, k);
}
void CGContextStrokeRect(CGContextRef g, CGRect r) { stroke(g, {{boxOf(r), true}}); }
static Poly ovalIn(const CGContext *g, CGRect r) {
  const double rx = r.size.width / 2, ry = r.size.height / 2;
  return oval(r.origin.x + rx, r.origin.y + ry, rx, ry, segments(std::max(std::fabs(rx), std::fabs(ry)) * grow(g->s.m)));
}
void CGContextFillEllipseInRect(CGContextRef g, CGRect r) { fillShape(g, {ovalIn(g, r)}); }
void CGContextStrokeEllipseInRect(CGContextRef g, CGRect r) { stroke(g, {{ovalIn(g, r), true}}); }
void CGContextMoveToPoint(CGContextRef g, CGFloat x, CGFloat y) { g->path.push_back({{{x, y}}, false}); }
void CGContextAddLineToPoint(CGContextRef g, CGFloat x, CGFloat y) {
  if (!g->path.empty()) g->path.back().p.push_back({x, y});
}
void CGContextAddQuadCurveToPoint(CGContextRef g, CGFloat cx, CGFloat cy, CGFloat x, CGFloat y) {
  if (g->path.empty()) return;
  Poly &p = g->path.back().p;
  const P2 a = p.back();
  for (int i = 1; i <= 16; i++) {
    const double u = i / 16., w = 1 - u;
    p.push_back({w * w * a.x + 2 * w * u * cx + u * u * x, w * w * a.y + 2 * w * u * cy + u * u * y});
  }
}
void CGContextClosePath(CGContextRef g) {
  if (!g->path.empty()) g->path.back().closed = true;
}
void CGContextFillPath(CGContextRef g) {
  Polys p;
  for (auto &s : g->path) p.push_back(std::move(s.p));
  g->path.clear();
  fillShape(g, std::move(p));
}
void CGContextStrokePath(CGContextRef g) {
  stroke(g, g->path);
  g->path.clear();
}
