// Outlines of installed fonts, as paint.cpp wants them. windows_fonts.cpp asks GDI, linux_fonts.cpp reads the files itself.
#pragma once
#include <vector>

namespace font {
struct P2 {
  double x, y;
};
typedef std::vector<P2> Poly;
typedef std::vector<Poly> Polys;

struct File;
File *open(const char *name, int weight);  // nullptr when it is not installed; with a null name anything that can be read. Stays open
double outline(File *f, int c, Polys &out);  // of a character: closed shapes, y up. Returns how far to go on. All as shares of the type size
}  // namespace font
