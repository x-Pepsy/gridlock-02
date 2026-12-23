// GRIDLOCK '02 on Windows: outlines of installed fonts, from GDI. See font.h.
#define NOMINMAX
#include <windows.h>

#include "font.h"

namespace font {
struct File {
  HFONT font;
};
static const int EM = 2048;

static HDC paper() {
  static HDC dc = CreateCompatibleDC(nullptr);
  return dc;
}
static double fx(const FIXED &f) { return (f.value + f.fract / 65536.) / EM; }

File *open(const char *name, int weight) {
  wchar_t w[LF_FACESIZE] = L"Arial", is[LF_FACESIZE] = {};
  if (name) MultiByteToWideChar(CP_UTF8, 0, name, -1, w, LF_FACESIZE);
  const HFONT f = CreateFontW(-EM, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, 0, w);
  const HGDIOBJ old = SelectObject(paper(), f);
  GetTextFaceW(paper(), LF_FACESIZE, is);
  SelectObject(paper(), old);
  if (name && lstrcmpiW(is, w)) {  // GDI has put something of its own in its place
    DeleteObject(f);
    return nullptr;
  }
  return new File{f};
}
double outline(File *f, int c, Polys &out) {
  static const MAT2 UPRIGHT = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
  const HGDIOBJ old = SelectObject(paper(), f->font);
  double adv = 0;
  GLYPHMETRICS gm = {};
  if (GetGlyphOutlineW(paper(), (UINT)c, GGO_METRICS | GGO_UNHINTED, &gm, 0, nullptr, &UPRIGHT) != GDI_ERROR) adv = (double)gm.gmCellIncX / EM;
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
        out.push_back(std::move(p));
      }
  }
  SelectObject(paper(), old);
  return adv;
}
}  // namespace font
