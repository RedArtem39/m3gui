// The 35 Material shapes and a live morph between them.
#include <cmath>
#include "core/app.hpp"
#include "m3/shapes.hpp"
#include "m3/bars.hpp"
#include "m3/layout.hpp"

namespace pg5 {
using namespace m3;

inline const char* kShapeNames[] = {
    "Circle", "Square", "Slanted", "Arch", "Fan", "Arrow", "SemiCircle", "Oval", "Pill", "Triangle", "Diamond", "ClamShell",
    "Pentagon", "Gem", "Sunny", "VerySunny", "Cookie4", "Cookie6", "Cookie7", "Cookie9", "Cookie12", "Ghostish", "Clover4",
    "Clover8", "Burst", "SoftBurst", "Boom", "SoftBoom", "Flower", "Puffy", "PuffyDiamond", "PixelCircle", "PixelTriangle",
    "Bun", "Heart"};

inline Element pageShapes(App& app) {
  static int current = 0;
  float wave = 0.5f - 0.5f * std::cos(app.time() * 1.2f);
  std::vector<Element> rows;
  rows.push_back(Text("Фигуры Material", theme().type.headlineSmall));
  rows.push_back(Text("Клик по большой фигуре — следующая, клик по любой в списке — морфинг в неё", theme().type.bodyMedium));
  rows.push_back(Row({MorphShape((MaterialShape)current, 220, theme().colors.primary, [] { current = (current + 1) % kMaterialShapeCount; }),
                      Text(kShapeNames[current], theme().type.headlineMedium)}, 32, Align::Center));
  rows.push_back(Row({LoadingIndicator(false, 72), LoadingIndicator(true, 72), LoadingIndicator(false, 72, wave)}, 20, Align::Center));
  std::vector<Element> head = std::move(rows);
  rows.clear();
  for (int i = 0; i < kMaterialShapeCount; i += 5) {
    std::vector<Element> r;
    for (int j = i; j < i + 5 && j < kMaterialShapeCount; j++)
      r.push_back(Column({MorphShape((MaterialShape)j, 80, theme().colors.primary, [j] { current = j; }),
                          Text(kShapeNames[j], theme().type.labelMedium)}, 6, Align::Center).width(112));
    rows.push_back(Row(std::move(r), 8));
  }
  return Column({Column(std::move(head), 16).padding(24),
                 Scroll(Column(std::move(rows), 16).padding(24)).flex(1).fillWidth()}).fill();
}

}  // namespace pg5
#ifndef M3_NO_MAIN
int main() {
  m3::App app({"shapes", "m3gui-shapes", 760, 860});
  app.run([](m3::App& a) { return pg5::pageShapes(a); });
}
#endif
