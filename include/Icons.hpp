#pragma once
#include <algorithm>
#include <cmath>
#include "imgui.h"

// This file is the same in desktop crimmusic and crimmusic-ios.
// Vector icons, so they stay sharp on a 3x iPhone screen. Coordinates are on a
// 24x24 grid (like the Lucide icon set the desktop app uses), scaled to `size`.
namespace icon {
    struct Grid {
        float cx, cy, s;
        ImVec2 operator()(float x, float y) const { return ImVec2(cx + (x - 12.0f) * s, cy + (y - 12.0f) * s); }
    };

    inline void play(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        dl->AddTriangleFilled(g(7, 4), g(20, 12), g(7, 20), c);
    }

    inline void pause(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        dl->AddRectFilled(g(6, 4), g(10, 20), c, size * 0.06f);
        dl->AddRectFilled(g(14, 4), g(18, 20), c, size * 0.06f);
    }

    inline void next(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        dl->AddTriangleFilled(g(4, 4.5f), g(16.5f, 12), g(4, 19.5f), c);
        dl->AddRectFilled(g(17.5f, 4.5f), g(20.5f, 19.5f), c, size * 0.04f);
    }

    inline void previous(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        dl->AddTriangleFilled(g(20, 4.5f), g(20, 19.5f), g(7.5f, 12), c);
        dl->AddRectFilled(g(3.5f, 4.5f), g(6.5f, 19.5f), c, size * 0.04f);
    }

    inline void shuffle(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        dl->PathLineTo(g(2, 18)); dl->PathLineTo(g(4, 18));
        dl->PathBezierCubicCurveTo(g(10, 18), g(10.5f, 6), g(16.5f, 6));
        dl->PathLineTo(g(21, 6));
        dl->PathStroke(c, w);
        dl->PathLineTo(g(2, 6)); dl->PathLineTo(g(4, 6));
        dl->PathBezierCubicCurveTo(g(10, 6), g(10.5f, 18), g(16.5f, 18));
        dl->PathLineTo(g(21, 18));
        dl->PathStroke(c, w);
        ImVec2 top[3] = { g(18, 2.5f), g(21.5f, 6), g(18, 9.5f) };
        ImVec2 bottom[3] = { g(18, 14.5f), g(21.5f, 18), g(18, 21.5f) };
        dl->AddPolyline(top, 3, c, w);
        dl->AddPolyline(bottom, 3, c, w);
    }

    inline void repeat(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float s = size / 24.0f;
        float w = std::max(1.5f, size * 0.085f);
        const float pi = 3.14159265f;
        dl->PathLineTo(g(3, 11));
        dl->PathArcTo(g(7, 10), 4 * s, pi, pi * 1.5f);
        dl->PathLineTo(g(21, 6));
        dl->PathStroke(c, w);
        dl->PathLineTo(g(21, 13));
        dl->PathArcTo(g(17, 14), 4 * s, 0.0f, pi * 0.5f);
        dl->PathLineTo(g(3, 18));
        dl->PathStroke(c, w);
        ImVec2 top[3] = { g(17, 2), g(21, 6), g(17, 10) };
        ImVec2 bottom[3] = { g(7, 22), g(3, 18), g(7, 14) };
        dl->AddPolyline(top, 3, c, w);
        dl->AddPolyline(bottom, 3, c, w);
    }

    // Two arrows going round in a circle, for "sync".
    inline void sync(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float s = size / 24.0f;
        float w = std::max(1.5f, size * 0.085f);
        const float pi = 3.14159265f;
        ImVec2 centre = g(12, 12);
        // Each arrow is half a circle (top one, then bottom one) with a point at its end.
        for (float start : { pi * 1.05f, pi * 0.05f }) {
            float end = start + pi * 0.8f;
            dl->PathArcTo(centre, 8 * s, start, end);
            dl->PathStroke(c, w);
            ImVec2 tip(centre.x + std::cos(end) * 8 * s, centre.y + std::sin(end) * 8 * s);
            ImVec2 along(-std::sin(end), std::cos(end));   // the way the circle goes at the end
            ImVec2 across(std::cos(end), std::sin(end));
            dl->AddTriangleFilled(ImVec2(tip.x + along.x * 3.5f * s, tip.y + along.y * 3.5f * s),
                                  ImVec2(tip.x - along.x * s + across.x * 3.5f * s, tip.y - along.y * s + across.y * 3.5f * s),
                                  ImVec2(tip.x - along.x * s - across.x * 3.5f * s, tip.y - along.y * s - across.y * 3.5f * s), c);
        }
    }

    inline void plus(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(2.0f, size * 0.1f);
        dl->AddLine(g(12, 5), g(12, 19), c, w);
        dl->AddLine(g(5, 12), g(19, 12), c, w);
    }

    inline void search(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.09f);
        dl->AddCircle(g(11, 11), 7 * size / 24.0f, c, 0, w);
        dl->AddLine(g(16.2f, 16.2f), g(21, 21), c, w);
    }

    inline void cross(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.09f);
        dl->AddLine(g(6, 6), g(18, 18), c, w);
        dl->AddLine(g(18, 6), g(6, 18), c, w);
    }

    inline void chevronDown(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        ImVec2 points[3] = { g(5, 9), g(12, 16), g(19, 9) };
        dl->AddPolyline(points, 3, c, std::max(2.0f, size * 0.1f));
    }

    inline void chevronLeft(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        ImVec2 points[3] = { g(15, 5), g(8, 12), g(15, 19) };
        dl->AddPolyline(points, 3, c, std::max(2.0f, size * 0.1f));
    }

    inline void download(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.09f);
        dl->AddLine(g(12, 3), g(12, 15), c, w);
        ImVec2 head[3] = { g(7, 10), g(12, 15), g(17, 10) };
        dl->AddPolyline(head, 3, c, w);
        dl->AddLine(g(4, 20), g(20, 20), c, w);
    }

    inline void check(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        ImVec2 points[3] = { g(4, 12.5f), g(9.5f, 18), g(20, 6) };
        dl->AddPolyline(points, 3, c, std::max(2.0f, size * 0.1f));
    }

    // A turning piece of a circle, for "busy".
    inline void spinner(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        float t = static_cast<float>(ImGui::GetTime()) * 6.0f;
        dl->PathArcTo(ImVec2(cx, cy), size * 0.4f, t, t + 4.2f);
        dl->PathStroke(c, std::max(2.0f, size * 0.1f));
    }

    inline void note(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float s = size / 24.0f;
        float w = std::max(1.5f, size * 0.08f);
        ImVec2 stem[4] = { g(9, 18), g(9, 5), g(21, 3), g(21, 16) };
        dl->AddPolyline(stem, 4, c, w);
        dl->AddCircleFilled(g(6, 18), 3 * s, c);
        dl->AddCircleFilled(g(18, 16), 3 * s, c);
    }

    // A small bar chart, for "stats".
    inline void stats(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float r = size * 0.05f;
        dl->AddRectFilled(g(4, 13), g(8, 20), c, r);
        dl->AddRectFilled(g(10, 5), g(14, 20), c, r);
        dl->AddRectFilled(g(16, 9), g(20, 20), c, r);
    }

    // Two four-pointed stars, for "For you".
    inline void sparkle(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        auto star = [&](float x, float y, float r) {
            float w = r * 0.28f;
            ImVec2 points[8] = { g(x, y - r), g(x + w, y - w), g(x + r, y), g(x + w, y + w),
                                 g(x, y + r), g(x - w, y + w), g(x - r, y), g(x - w, y - w) };
            dl->AddConcavePolyFilled(points, 8, c);
        };
        star(10, 13, 9);
        star(19, 5, 4);
    }

    // Three bouncing bars next to the song that's playing.
    inline void equalizer(ImDrawList* dl, float cx, float cy, float size, ImU32 c, bool moving) {
        float t = static_cast<float>(ImGui::GetTime());
        float barW = size * 0.2f;
        for (int i = 0; i < 3; i++) {
            float h = moving ? (0.35f + 0.65f * (0.5f + 0.5f * std::sin(t * (5.0f + i * 1.7f) + i * 1.3f))) : 0.35f;
            float x = cx - size / 2 + i * (barW + size * 0.2f);
            dl->AddRectFilled(ImVec2(x, cy + size / 2 - size * h), ImVec2(x + barW, cy + size / 2), c, barW * 0.4f);
        }
    }

    inline void heart(ImDrawList* dl, float cx, float cy, float size, ImU32 c, bool filled) {
        Grid g{cx, cy, size / 24.0f};
        dl->PathLineTo(g(12, 20.5f));
        dl->PathBezierCubicCurveTo(g(4, 14.5f), g(2, 11.5f), g(2, 8.5f));
        dl->PathBezierCubicCurveTo(g(2, 3), g(9, 1.8f), g(12, 6.5f));
        dl->PathBezierCubicCurveTo(g(15, 1.8f), g(22, 3), g(22, 8.5f));
        dl->PathBezierCubicCurveTo(g(22, 11.5f), g(20, 14.5f), g(12, 20.5f));
        if (filled) dl->PathFillConcave(c);
        else dl->PathStroke(c, std::max(1.5f, size * 0.085f));
    }

    inline void heart_(ImDrawList* dl, float cx, float cy, float size, ImU32 c) { heart(dl, cx, cy, size, c, true); }
    inline void heartEmpty(ImDrawList* dl, float cx, float cy, float size, ImU32 c) { heart(dl, cx, cy, size, c, false); }

    inline void dots(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        for (int i = -1; i <= 1; i++) dl->AddCircleFilled(ImVec2(cx + i * size * 0.3f, cy), size * 0.09f, c);
    }

    inline void dotSmall(ImDrawList* dl, float cx, float cy, float size, ImU32 c) { dl->AddCircleFilled(ImVec2(cx, cy), size * 0.1f, c); }

    inline void menu(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        for (float y : { 6.0f, 12.0f, 18.0f }) dl->AddLine(g(4, y), g(20, y), c, std::max(1.5f, size * 0.09f));
    }

    // Lines with a note: the queue.
    inline void queue(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        dl->AddLine(g(3, 5), g(16, 5), c, w);
        dl->AddLine(g(3, 11), g(12, 11), c, w);
        dl->AddLine(g(3, 17), g(9, 17), c, w);
        dl->AddLine(g(19.5f, 8), g(19.5f, 18), c, w);
        dl->AddLine(g(19.5f, 8), g(22.5f, 10), c, w);
        dl->AddCircleFilled(g(16.8f, 18), 2.8f * size / 24.0f, c);
    }

    // Three sliders: sound.
    inline void sliders(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        const float knob[3] = { 15, 7, 12 };
        for (int i = 0; i < 3; i++) {
            float x = 5.0f + i * 7;
            dl->AddLine(g(x, 3), g(x, 21), c, w);
            dl->AddCircleFilled(g(x, knob[i]), 3.2f * size / 24.0f, c);
        }
    }

    inline void moon(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        // a circle with a bite out of it: the outer arc there, the inner one back
        Grid g{cx, cy, size / 24.0f};
        float s = size / 24.0f;
        dl->PathArcTo(g(12, 12), 9 * s, 0.0f, 4.712f, 28);
        dl->PathArcTo(g(16.5f, 7.5f), 6.36f * s, 3.927f, 0.785f, 20);
        dl->PathFillConcave(c);
    }

    inline void pencil(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        ImVec2 body[5] = { g(4, 20), g(5, 15), g(16, 4), g(20, 8), g(9, 19) };
        dl->AddPolyline(body, 5, c, std::max(1.5f, size * 0.085f), ImDrawFlags_Closed);
    }

    inline void trash(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        dl->AddLine(g(4, 6.5f), g(20, 6.5f), c, w);
        ImVec2 lid[4] = { g(9, 6), g(9, 3), g(15, 3), g(15, 6) };
        dl->AddPolyline(lid, 4, c, w);
        ImVec2 can[4] = { g(6, 7), g(7, 21), g(17, 21), g(18, 7) };
        dl->AddPolyline(can, 4, c, w);
    }

    inline void person(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        dl->AddCircleFilled(g(12, 7.5f), 4.2f * size / 24.0f, c);
        dl->PathArcTo(g(12, 21), 8 * size / 24.0f, 3.14159f, 6.28318f, 20);
        dl->PathFillConvex(c);
    }

    inline void disc(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        float w = std::max(1.5f, size * 0.085f);
        dl->AddCircle(ImVec2(cx, cy), size * 0.4f, c, 0, w);
        dl->AddCircleFilled(ImVec2(cx, cy), size * 0.11f, c);
    }

    inline void grid(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        for (float x : { 4.0f, 13.5f }) for (float y : { 4.0f, 13.5f }) dl->AddRectFilled(g(x, y), g(x + 6.5f, y + 6.5f), c, size * 0.06f);
    }

    inline void list(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        for (float y : { 5.5f, 12.0f, 18.5f }) {
            dl->AddRectFilled(g(3, y - 1.8f), g(6.6f, y + 1.8f), c, size * 0.04f);
            dl->AddLine(g(9.5f, y), g(21, y), c, std::max(1.5f, size * 0.085f));
        }
    }

    inline void share(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        dl->AddLine(g(12, 3), g(12, 15), c, w);
        ImVec2 head[3] = { g(7.5f, 7), g(12, 2.5f), g(16.5f, 7) };
        dl->AddPolyline(head, 3, c, w);
        ImVec2 box[6] = { g(8, 11), g(4.5f, 11), g(4.5f, 21), g(19.5f, 21), g(19.5f, 11), g(16, 11) };
        dl->AddPolyline(box, 6, c, w);
    }

    inline void trophy(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        dl->PathLineTo(g(7, 3)); dl->PathLineTo(g(17, 3)); dl->PathLineTo(g(17, 9));
        dl->PathBezierCubicCurveTo(g(17, 13.5f), g(14, 15), g(12, 15));
        dl->PathBezierCubicCurveTo(g(10, 15), g(7, 13.5f), g(7, 9));
        dl->PathFillConvex(c);
        dl->AddCircle(g(6.3f, 7), 3 * size / 24.0f, c, 0, w);
        dl->AddCircle(g(17.7f, 7), 3 * size / 24.0f, c, 0, w);
        dl->AddLine(g(12, 14), g(12, 19), c, w * 1.3f);
        dl->AddLine(g(7.5f, 20), g(16.5f, 20), c, w * 1.6f);
    }

    inline void blend(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        float w = std::max(1.5f, size * 0.085f);
        dl->AddCircle(ImVec2(cx - size * 0.15f, cy), size * 0.28f, c, 0, w);
        dl->AddCircle(ImVec2(cx + size * 0.15f, cy), size * 0.28f, c, 0, w);
    }

    inline void eye(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        dl->PathLineTo(g(2, 12));
        dl->PathBezierQuadraticCurveTo(g(12, 2), g(22, 12));
        dl->PathBezierQuadraticCurveTo(g(12, 22), g(2, 12));
        dl->PathStroke(c, std::max(1.5f, size * 0.085f));
        dl->AddCircleFilled(g(12, 12), 3.3f * size / 24.0f, c);
    }

    inline void cloud(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float s = size / 24.0f;
        dl->AddCircleFilled(g(8, 14), 5 * s, c);
        dl->AddCircleFilled(g(14, 10.5f), 6 * s, c);
        dl->AddCircleFilled(g(18.5f, 15), 4 * s, c);
        dl->AddRectFilled(g(8, 14), g(18.5f, 19), c);
    }

    inline void box(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        Grid g{cx, cy, size / 24.0f};
        float w = std::max(1.5f, size * 0.085f);
        dl->AddRect(g(3, 4), g(21, 9), c, size * 0.05f, w);
        ImVec2 body[4] = { g(4.5f, 9), g(4.5f, 20.5f), g(19.5f, 20.5f), g(19.5f, 9) };
        dl->AddPolyline(body, 4, c, w);
        dl->AddLine(g(10, 13), g(14, 13), c, w);
    }

    // Two small lines to drag something by.
    inline void grip(ImDrawList* dl, float cx, float cy, float size, ImU32 c) {
        for (float y : { -0.2f, 0.0f, 0.2f }) dl->AddLine(ImVec2(cx - size * 0.35f, cy + y * size), ImVec2(cx + size * 0.35f, cy + y * size), c, 1.8f);
    }

    inline void flame(ImDrawList* dl, float cx, float cy, float size, ImU32 outer, ImU32 inner, float t) {
        // t makes it flicker; a constant t keeps it still
        Grid g{cx, cy, size / 24.0f};
        auto shape = [&](float k, float sway, ImU32 c) {
            float tip = 1.5f + std::sin(t * 7.3f) * 0.9f;
            auto p = [&](float x, float y) { return g(12 + (x - 12) * k + sway * (21 - y) * 0.06f, 21.5f + (y - 21.5f) * k); };
            dl->PathLineTo(p(12, 22));
            dl->PathBezierCubicCurveTo(p(5, 22), p(3.5f, 16), p(6, 11.5f));
            dl->PathBezierCubicCurveTo(p(7, 13.5f), p(8.5f, 13.5f), p(9, 12));
            dl->PathBezierCubicCurveTo(p(8.5f, 8), p(11, 4.5f), p(13.5f, tip));
            dl->PathBezierCubicCurveTo(p(13.5f, 6.5f), p(20, 10), p(19.5f, 16));
            dl->PathBezierCubicCurveTo(p(19.2f, 20), p(16, 22), p(12, 22));
            dl->PathFillConcave(c);
        };
        shape(1.0f, std::sin(t * 4.1f) * 1.2f, outer);
        shape(0.55f, std::sin(t * 5.7f + 1) * 1.6f, inner);
    }
}
