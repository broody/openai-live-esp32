// SPDX-License-Identifier: Apache-2.0
// Rasterize the 320 x 240 artwork on the build host.
#include "FaceAtlas.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace face;
namespace {
constexpr int ss = 4;
constexpr unsigned black = 0x0e0a07, cream = 0xffebb2;
constexpr unsigned mint = 0x5aecc3, amber = 0xf6bd62, red = 0xff7264;
struct Canvas {
  static constexpr int W = 320 * ss, H = 240 * ss;
  std::vector<unsigned> pixels = std::vector<unsigned>(W * H, black);
  void oval(double x, double y, double a, double b, unsigned c = cream,
            double skew = 0) {
    for (int j = std::max(0, int((y - b) * ss));
         j < std::min(H, int((y + b) * ss) + 1); j++) {
      double dy = (j + .5) / ss - y, d = 1 - dy * dy / (b * b);
      if (d <= 0)
        continue;
      double r = a * std::sqrt(d), mid = x + dy * skew;
      int l = std::clamp(int(std::round((mid - r) * ss)), 0, W);
      int h = std::clamp(int(std::round((mid + r) * ss)), 0, W);
      std::fill(pixels.begin() + j * W + l, pixels.begin() + j * W + h, c);
    }
  }
  void curve(double x0, double y0, double x1, double y1, double x2, double y2,
             double x3, double y3, double width, unsigned c = cream) {
    int steps =
        int(2 * ss *
            (std::abs(x3 - x0) + std::abs(y3 - y0) + std::abs(y2 - y0) + 15));
    for (int i = 0; i <= steps; i++) {
      double t = double(i) / steps, s = 1 - t;
      auto val = [&](double a, double b, double d, double e) {
        return s * s * s * a + 3 * s * s * t * b + 3 * s * t * t * d +
               t * t * t * e;
      };
      oval(val(x0, x1, x2, x3), val(y0, y1, y2, y3), width / 2, width / 2, c);
    }
  }
  void line(double x, double y, double X, double Y, double width,
            unsigned c = cream) {
    curve(x, y, x, y, X, Y, X, Y, width, c);
  }
  void cheeks() {
    line(23, 151, 44, 156, 9.3);
    line(22, 175, 44, 169, 9.5);
    line(37, 192, 52, 180, 9.7);
    line(275, 153, 296, 147, 9.2);
    line(276, 166, 298, 171, 9.2);
    line(270, 177, 286, 190, 9.6);
  }
  void gaze(int index) {
    const double open[] = {1, .82, .48, .21, .066};
    const int direction = index / 5;
    const double f = open[index % 5], dx[] = {0, 7.5, -7.},
                 dy[] = {-1.5, 1., -2.};
    for (int side : {-1, 1}) {
      const bool l = side < 0;
      const double x = l ? 95.5 : 224, y = (l ? 92.5 : 89.5) + 8 * (1 - f);
      if (index % 5 == 4) {
        curve(x - 45, y + 3, x - 26, y - 6, x + 22, y - 8, x + 45, y + 2, 10.5);
        continue;
      }
      const double r = l ? 54.5 : 52., h = l ? 70. : 68.;
      oval(x, y, r, h * f, cream, l ? .052 : -.012);
      // A few pixels of convergence keep the gaze on someone facing the panel.
      // Level the pupils across the slightly asymmetric outlines.
      oval(x + dx[direction] - side * 4.5, y + (dy[direction] + side * 1.5) * f,
           l ? 25 : 24.5, 26.5 * f, black, .02);
    }
  }
  void smile(int frame) {
    double a = frame ? double(1 + (frame - 1) % openings) / openings : 0;
    double round = frame ? double((frame - 1) / openings) * .5 : 0;
    // Keep both corners of the grin while opening the lower jaw. A softer
    // high-frequency component narrows the lips for rounded vowels.
    double bend = std::sqrt(a);
    double width = 38.5 + (4. - 17. * round) * bend;
    double y = 177.8 + 3.4 * a + 11 * round * a;
    double l = 161 - width, r = 161 + width;
    double bottom = 32. + 23. * a - 13 * round * a;
    double top = 32. - 37. * bend - 19. * round * a;
    double c = width * (.58 + .18 * bend + .29 * round * a);
    double w = 10.6 - 1.6 * bend;
    curve(l, y + 1, 161 - c, y + bottom, 161 + c, y + bottom - 1, r, y - 1, w);
    if (frame)
      curve(l, y + 1, 161 - c, y + top, 161 + c, y + top - 1, r, y - 1, w);
  }
  void indicator(int mode) {
    if (mode == Connecting) {
      for (int x : {295, 302, 309})
        oval(x, 16, 2, 2, amber);
    } else if (mode == Camera) {
      for (int y = 11; y <= 20; y++)
        line(293, y, 304, y, 2.8, mint);
      for (int i = 0; i < 5; i++)
        line(307 + i, 14 - i, 307 + i, 17 + i, 1.3, mint);
    } else if (mode == Offline) {
      curve(293, 14, 297, 9, 307, 9, 311, 14, 2.4, amber);
      curve(297, 18, 300, 15, 304, 15, 307, 18, 2.4, amber);
      oval(302, 22, 1.6, 1.6, amber);
      line(295, 8, 309, 23, 2, red);
    } else if (mode != None) {
      unsigned color = mode == Muted ? red : mode == Standby ? amber : mint;
      line(302, 10, 302, 15, 6.6, color);
      curve(296, 14, 296, 24, 308, 24, 308, 14, 2, color);
      line(302, 21, 302, 24, 2, color);
      if (mode == Muted) {
        line(294, 8, 310, 24, 5, black);
        line(294, 8, 310, 24, 2, red);
      }
    }
  }
  void write(FILE *file, const Tiles &tile) {
    for (int y = tile.y; y < tile.y + tile.h; y++)
      for (int x = tile.x; x < tile.x + tile.w; x++) {
        unsigned r = 0, g = 0, b = 0;
        for (int j = y * ss; j < (y + 1) * ss; j++)
          for (int i = x * ss; i < (x + 1) * ss; i++) {
            unsigned v = pixels[j * W + i];
            r += v >> 16;
            g += (v >> 8) & 255;
            b += v & 255;
          }
        unsigned v = ((r / (ss * ss)) >> 3) << 11 |
                     ((g / (ss * ss)) >> 2) << 5 | ((b / (ss * ss)) >> 3);
        std::fputc(v & 255, file);
        std::fputc(v >> 8, file);
      }
  }
};
} // namespace
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  FILE *file = std::fopen(argv[1], "wb");
  if (!file)
    return 1;
  for (auto tile : {base, eyes, mouth, icon}) {
    for (int i = 0; i < tile.count; i++) {
      Canvas c;
      c.cheeks();
      if (tile.offset == eyes.offset)
        c.gaze(i);
      if (tile.offset == mouth.offset)
        c.smile(i);
      if (tile.offset == icon.offset)
        c.indicator(i);
      c.write(file, tile);
    }
  }
  bool ok = !std::ferror(file) && std::ftell(file) == long(icon.end());
  return std::fclose(file) != 0 || !ok;
}
