// A dark panel behind a framed box, as the game's own menus have them: a gradient a little lighter toward its foot,
// its edges fading out over `feather` (so it reaches a little past the frame's wisps of ice and blurs away), drawn as
// one mesh whose outer points are see-through. <kf4-panel> (equipment mod), <jr-panel> (journal mod), absolutely
// placed under the box's content and its ice (z-index -1 in a box with a z-index).
//
// Attributes: top="#000000d0" bottom="#1c1f24c0" (the colours at the top and the foot, RRGGBBAA), feather="18" (dp),
// hole="34" (dp in from each edge: the middle left out, for a box the game darkens itself, the journal's model's).
#pragma once

#include <RmlUi/Core.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace panel {

struct Rgba {
    float r, g, b, a;
};

inline Rgba parse(const Rml::String &hex, Rgba fallback) {
    if (hex.size() != 9 || hex[0] != '#') {
        return fallback;
    }
    unsigned long v = std::strtoul(hex.c_str() + 1, nullptr, 16);
    return {float(v >> 24 & 0xFF), float(v >> 16 & 0xFF), float(v >> 8 & 0xFF), float(v & 0xFF) / 255.0f};
}

class PanelElement final : public Rml::Element {
public:
    explicit PanelElement(const Rml::String &tag) : Rml::Element(tag) {}

protected:
    void OnRender() override {
        Rml::RenderManager *render = GetRenderManager();
        if (render == nullptr) {
            return;
        }
        Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Border);
        float dp = GetContext() != nullptr ? GetContext()->GetDensityIndependentPixelRatio() : 1.0f;
        float opacity = GetComputedValues().opacity();
        if (size.x <= 0 || size.y <= 0) {
            return;
        }
        if (!geometry_ || size != size_ || dp != dp_ || opacity != opacity_) {
            size_ = size, dp_ = dp, opacity_ = opacity;
            geometry_ = render->MakeGeometry(make_mesh(size, dp, opacity));
        }
        geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Border));
    }

    void OnAttributeChange(const Rml::ElementAttributes &changed) override {
        Rml::Element::OnAttributeChange(changed);
        geometry_ = Rml::Geometry(); // (made again)
    }

private:
    Rml::Mesh make_mesh(Rml::Vector2f size, float dp, float opacity) {
        Rgba top = parse(GetAttribute<Rml::String>("top", ""), {0, 0, 0, 0.82f});
        Rgba bottom = parse(GetAttribute<Rml::String>("bottom", ""), {28, 31, 36, 0.72f});
        float feather = std::min(GetAttribute<float>("feather", 18.0f) * dp, std::min(size.x, size.y) * 0.5f);
        float hole = GetAttribute<float>("hole", -1.0f) * dp;
        bool hollow = hole > feather && hole * 2 < std::min(size.x, size.y);
        // the lines of the mesh across and down: the edge, the feather's inner edge, (the hole's edges,) the other side
        std::vector<float> xs = {0, feather}, ys = {0, feather};
        if (hollow) {
            xs.push_back(hole), xs.push_back(size.x - hole);
            ys.push_back(hole), ys.push_back(size.y - hole);
        }
        xs.push_back(size.x - feather), xs.push_back(size.x);
        ys.push_back(size.y - feather), ys.push_back(size.y);
        int n = int(xs.size()), m = int(ys.size());
        Rml::Mesh mesh;
        for (int j = 0; j < m; j++) {
            float t = ys[size_t(j)] / size.y;
            Rgba c = {top.r + (bottom.r - top.r) * t, top.g + (bottom.g - top.g) * t, top.b + (bottom.b - top.b) * t,
                      top.a + (bottom.a - top.a) * t};
            for (int i = 0; i < n; i++) {
                bool inside = i > 0 && i < n - 1 && j > 0 && j < m - 1; // (the outer edge's points are see-through)
                float a = inside ? c.a * opacity : 0.0f;
                Rml::Vertex v;
                v.position = Rml::Vector2f(xs[size_t(i)], ys[size_t(j)]);
                v.colour = Rml::ColourbPremultiplied(Rml::byte(c.r * a + 0.5f), Rml::byte(c.g * a + 0.5f),
                                                     Rml::byte(c.b * a + 0.5f), Rml::byte(a * 255.0f + 0.5f));
                v.tex_coord = Rml::Vector2f(0, 0);
                mesh.vertices.push_back(v);
            }
        }
        for (int j = 0; j + 1 < m; j++) {
            for (int i = 0; i + 1 < n; i++) {
                if (hollow && i == 2 && j == 2) {
                    continue; // (the hole)
                }
                int a = j * n + i, b = a + 1, c = a + n, d = c + 1;
                mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
            }
        }
        return mesh;
    }

    Rml::Geometry geometry_;
    Rml::Vector2f size_;
    float dp_ = 0, opacity_ = -1;
};

} // namespace panel
