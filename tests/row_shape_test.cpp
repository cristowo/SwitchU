#include "core/AppLayoutMode.hpp"

#include <cassert>
#include <cmath>
#include <initializer_list>

// The one-row view: no shape lets a tile touch the next one, at rest.
int main() {
    for (const RowShape shape : {RowShape::Square, RowShape::Tall, RowShape::Wide}) {
        const RowTile t = rowTile(shape);
        const float focus = t.width * t.scaleFocus, near = t.width * t.scaleNear,
                    far = t.width * t.scaleFar;
        assert(t.stepFocus - (focus + near) * 0.5f >= 12.f);
        assert(t.stepSide - (near + far) * 0.5f >= 3.f);
        // The third tile of each side still shows at the edge of a 1280 canvas.
        assert(t.stepFocus + t.stepSide - far * 0.5f < 640.f);
    }
    // The wide art (460x215) fills its tile inside the 8 px frame.
    const RowTile wide = rowTile(RowShape::Wide);
    assert(std::fabs((wide.width - 16.f) / (wide.height - 16.f) - 460.f / 215.f) < 0.01f);
    const RowTile tall = rowTile(RowShape::Tall);
    assert(tall.height == tall.width * 1.5f);
    return 0;
}
