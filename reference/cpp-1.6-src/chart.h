// Nautical chart: progressive CPU depth raster (bands, contours) + overlays drawn with the UI batch
#pragma once
#include "ui.h"
#include "common.h"

namespace lfx {
class ChartRaster {
 public:
  void request(double cx, double cz, double span, int res);
  void work(double budgetMs);
  void draw(UI& ui, Rect r, double cx, double cz, double span);  // r: square-ish view; scale = min(w,h)/span
  bool done = false; double cx = 0, cz = 0, span = 0; int res = 0;
 private:
  GLuint tex[2] = {0, 0}; int back = 0; bool frontValid = false; double fcx = 0, fcz = 0, fspan = 0;
  std::vector<uint8_t> img; std::vector<int8_t> band; int row = 0; std::string key;
  void upload(int idx, const uint8_t* px, int n);
};
extern const uint8_t CHART_FILL[6][3];
extern const double CHART_BANDS[6];
void drawChartOverlays(UI& ui, const std::function<float(double)>& tx, const std::function<float(double)>& tz, double sc, double span, double x0, double z0, double x1, double z1);
}  // namespace lfx
