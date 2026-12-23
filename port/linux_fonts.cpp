// GRIDLOCK '02 on Linux: outlines of installed fonts. Fontconfig finds the file, FreeType reads it. See font.h.
// Both libraries come with every desktop. They are opened when the game starts, so that building it needs none of their headers.
#include <dlfcn.h>
#include <strings.h>

#include <cstdio>

#include "font.h"

namespace {
struct FcPattern;
typedef unsigned char FcChar8;
struct FT_Vector {
  long x, y;
};
struct FT_Outline {
  short n_contours, n_points;
  FT_Vector *points;
  char *tags;
  short *contours;
  int flags;
};
struct FT_Generic {
  void *data, *finalizer;
};
struct FT_GlyphSlotRec {
  void *library, *face, *next;
  unsigned glyph_index;
  FT_Generic generic;
  struct {
    long width, height, horiBearingX, horiBearingY, horiAdvance, vertBearingX, vertBearingY, vertAdvance;
  } metrics;
  long linearHoriAdvance, linearVertAdvance;
  FT_Vector advance;
  unsigned format;
  struct {
    unsigned rows, width;
    int pitch;
    unsigned char *buffer;
    unsigned short num_grays;
    unsigned char pixel_mode, palette_mode;
    void *palette;
  } bitmap;
  int bitmap_left, bitmap_top;
  FT_Outline outline;
};
struct FT_FaceRec {
  long num_faces, face_index, face_flags, style_flags, num_glyphs;
  char *family_name, *style_name;
  int num_fixed_sizes;
  void *available_sizes;
  int num_charmaps;
  void *charmaps;
  FT_Generic generic;
  long bbox[4];
  unsigned short units_per_EM;
  short ascender, descender, height, max_advance_width, max_advance_height, underline_position, underline_thickness;
  FT_GlyphSlotRec *glyph;
};
typedef FT_FaceRec *FT_Face;
struct FT_Outline_Funcs {
  int (*move_to)(const FT_Vector *, void *);
  int (*line_to)(const FT_Vector *, void *);
  int (*conic_to)(const FT_Vector *, const FT_Vector *, void *);
  int (*cubic_to)(const FT_Vector *, const FT_Vector *, const FT_Vector *, void *);
  int shift;
  long delta;
};
const long SCALABLE = 1;       // FT_FACE_FLAG_SCALABLE
const int NO_SCALE = 1;        // FT_LOAD_NO_SCALE: the font's own units
const unsigned OUTLINE = 'o' << 24 | 'u' << 16 | 't' << 8 | 'l';

#define FC(X)                                                                \
  X(int, FcInit, ())                                                         \
  X(FcPattern *, FcPatternCreate, ())                                        \
  X(void, FcPatternDestroy, (FcPattern *))                                   \
  X(int, FcPatternAddString, (FcPattern *, const char *, const FcChar8 *))   \
  X(int, FcPatternAddInteger, (FcPattern *, const char *, int))              \
  X(int, FcPatternAddBool, (FcPattern *, const char *, int))                 \
  X(int, FcPatternGetString, (const FcPattern *, const char *, int, FcChar8 **)) \
  X(int, FcPatternGetInteger, (const FcPattern *, const char *, int, int *)) \
  X(int, FcConfigSubstitute, (void *, FcPattern *, int))                     \
  X(void, FcDefaultSubstitute, (FcPattern *))                                \
  X(FcPattern *, FcFontMatch, (void *, FcPattern *, int *))
#define FT(X)                                                                \
  X(int, FT_Init_FreeType, (void **))                                        \
  X(int, FT_New_Face, (void *, const char *, long, FT_Face *))               \
  X(int, FT_Done_Face, (FT_Face))                                            \
  X(int, FT_Load_Char, (FT_Face, unsigned long, int))                        \
  X(int, FT_Outline_Decompose, (FT_Outline *, const FT_Outline_Funcs *, void *))
#define X(r, name, args) r(*name) args = nullptr;
FC(X) FT(X)
#undef X
void *library = nullptr;

bool ready() {
  static const bool ok = [] {
    void *c = dlopen("libfontconfig.so.1", RTLD_NOW), *t = dlopen("libfreetype.so.6", RTLD_NOW);
    bool all = c && t;
#define X(r, name, args) all = all && (name = (r(*) args)dlsym(c, #name));
    FC(X)
#undef X
#define X(r, name, args) all = all && (name = (r(*) args)dlsym(t, #name));
    FT(X)
#undef X
    if (all && FcInit() && !FT_Init_FreeType(&library)) return true;
    fprintf(stderr, "gridlock: libfontconfig.so.1 and libfreetype.so.6 are needed for lettering; signs and menus stay empty.\n");
    return false;
  }();
  return ok;
}

struct Pen {
  font::Polys *out;
  font::P2 at{0, 0};
  double k;
  font::P2 pt(const FT_Vector *v) const { return {v->x * k, v->y * k}; }
  void to(font::P2 p) { out->back().push_back(at = p); }
};
int moveTo(const FT_Vector *a, void *q) {
  Pen &p = *(Pen *)q;
  p.out->emplace_back();
  p.to(p.pt(a));
  return 0;
}
int lineTo(const FT_Vector *a, void *q) {
  Pen &p = *(Pen *)q;
  p.to(p.pt(a));
  return 0;
}
int conicTo(const FT_Vector *m_, const FT_Vector *z_, void *q) {
  Pen &p = *(Pen *)q;
  const font::P2 a = p.at, m = p.pt(m_), z = p.pt(z_);
  for (int t = 1; t <= 8; t++) {
    const double u = t / 8., w = 1 - u;
    p.to({w * w * a.x + 2 * w * u * m.x + u * u * z.x, w * w * a.y + 2 * w * u * m.y + u * u * z.y});
  }
  return 0;
}
int cubicTo(const FT_Vector *m_, const FT_Vector *n_, const FT_Vector *z_, void *q) {
  Pen &p = *(Pen *)q;
  const font::P2 a = p.at, m = p.pt(m_), n = p.pt(n_), z = p.pt(z_);
  for (int t = 1; t <= 12; t++) {
    const double u = t / 12., w = 1 - u, A = w * w * w, B = 3 * w * w * u, C = 3 * w * u * u, D = u * u * u;
    p.to({A * a.x + B * m.x + C * n.x + D * z.x, A * a.y + B * m.y + C * n.y + D * z.y});
  }
  return 0;
}
}  // namespace

namespace font {
struct File {
  FT_Face face;
};

File *open(const char *name, int weight) {
  if (!ready()) return nullptr;
  FcPattern *p = FcPatternCreate();
  FcPatternAddString(p, "family", (const FcChar8 *)(name ? name : "sans-serif"));
  FcPatternAddInteger(p, "weight", weight >= 900 ? 210 : weight >= 700 ? 200 : weight >= 500 ? 100 : 80);
  FcPatternAddBool(p, "scalable", 1);
  FcPatternAddBool(p, "variable", 0);  // of a variable font its named instances
  if (!name) FcConfigSubstitute(nullptr, p, 0);
  FcDefaultSubstitute(p);
  int res = 0, index = 0;
  FcPattern *m = FcFontMatch(nullptr, p, &res);
  FcPatternDestroy(p);
  if (!m) return nullptr;
  bool same = !name;  // Fontconfig always has an answer; is it the font that was asked for?
  FcChar8 *s = nullptr;
  for (int i = 0; !same && !FcPatternGetString(m, "family", i, &s); i++) same = !strcasecmp((const char *)s, name);
  File *f = nullptr;
  FT_Face face = nullptr;
  FcPatternGetInteger(m, "index", 0, &index);
  if (same && !FcPatternGetString(m, "file", 0, &s) && !FT_New_Face(library, (const char *)s, index, &face)) {
    if (face->face_flags & SCALABLE && face->units_per_EM)
      f = new File{face};
    else
      FT_Done_Face(face);
  }
  FcPatternDestroy(m);
  return f;
}
double outline(File *f, int c, Polys &out) {
  if (FT_Load_Char(f->face, (unsigned long)c, NO_SCALE)) return 0;
  FT_GlyphSlotRec *g = f->face->glyph;
  const double k = 1. / f->face->units_per_EM;
  static const FT_Outline_Funcs DRAW = {moveTo, lineTo, conicTo, cubicTo, 0, 0};
  Pen p{&out, {0, 0}, k};
  if (g->format == OUTLINE) FT_Outline_Decompose(&g->outline, &DRAW, &p);
  return g->metrics.horiAdvance * k;
}
}  // namespace font
