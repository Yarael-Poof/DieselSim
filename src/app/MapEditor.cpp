#include "MapEditor.h"
#include "Widgets.h"

#include <algorithm>
#include <cmath>

namespace ui {

MapEditor::MapEditor()
{
    setWantsKeyboardFocus(true);
}

void MapEditor::setMap(ds::Map2D* m)
{
    map = m;
    ax = ay = bx = by = 0;
    typing.clear();
    selectionChanged();
    repaint();
}

void MapEditor::setOperatingPoint(float x, float y, bool valid)
{
    if (map == nullptr) return;
    float fx, fy;
    map->position(x, y, fx, fy);
    if (valid != opValid || std::abs(fx - opX) > 0.01f || std::abs(fy - opY) > 0.01f)
    {
        opX = fx; opY = fy; opValid = valid;
        repaint();
    }
}

juce::Rectangle<float> MapEditor::cellRect(int ix, int iy) const
{
    const float w = ((float) getWidth() - headerW) / (float) map->nx();
    const float h = std::min(34.0f, ((float) getHeight() - headerH) / (float) map->ny());
    return { headerW + (float) ix * w, headerH + (float) iy * h, w, h };
}

bool MapEditor::cellAt(juce::Point<float> p, int& ix, int& iy) const
{
    if (map == nullptr) return false;
    const auto c0 = cellRect(0, 0);
    ix = (int) std::floor((p.x - c0.getX()) / c0.getWidth());
    iy = (int) std::floor((p.y - c0.getY()) / c0.getHeight());
    ix = std::clamp(ix, 0, map->nx() - 1);
    iy = std::clamp(iy, 0, map->ny() - 1);
    return true;
}

template <typename F>
void MapEditor::forSelection(F&& f)
{
    if (map == nullptr) return;
    for (int iy = std::min(ay, by); iy <= std::max(ay, by); ++iy)
        for (int ix = std::min(ax, bx); ix <= std::max(ax, bx); ++ix)
            f(ix, iy);
    selectionChanged();
    repaint();
}

void MapEditor::stepSelection(int steps)
{
    forSelection([&](int ix, int iy) { map->set(ix, iy, map->at(ix, iy) + (float) steps * map->step); });
}

void MapEditor::scaleSelection(float percent)
{
    forSelection([&](int ix, int iy) { map->set(ix, iy, map->at(ix, iy) * (1.0f + percent / 100.0f)); });
}

void MapEditor::setSelection(float value)
{
    forSelection([&](int ix, int iy) { map->set(ix, iy, value); });
}

void MapEditor::resetSelectionToStock()
{
    forSelection([&](int ix, int iy) { map->set(ix, iy, map->stock(ix, iy)); });
}

juce::String MapEditor::selectionInfo() const
{
    if (map == nullptr) return {};
    const int n = (std::abs(bx - ax) + 1) * (std::abs(by - ay) + 1);
    float sum = 0, stockSum = 0;
    for (int iy = std::min(ay, by); iy <= std::max(ay, by); ++iy)
        for (int ix = std::min(ax, bx); ix <= std::max(ax, bx); ++ix) { sum += map->at(ix, iy); stockSum += map->stock(ix, iy); }
    const float mean = sum / (float) n, stockMean = stockSum / (float) n;
    juce::String s;
    s << n << (n == 1 ? " cell" : " cells") << "   value " << fmt(mean, map->decimals) << " " << map->unit
      << "   stock " << fmt(stockMean, map->decimals);
    if (std::abs(stockMean) > 1e-6f)
        s << "   (" << (mean >= stockMean ? "+" : "") << juce::String((mean / stockMean - 1.0f) * 100.0f, 1) << " %)";
    if (typing.isNotEmpty()) s << "      new value: " << typing << "_";
    return s;
}

void MapEditor::selectionChanged()
{
    if (onSelectionChanged) onSelectionChanged();
}

void MapEditor::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
    if (map == nullptr) return;

    float lo = map->at(0, 0), hi = lo;
    for (int iy = 0; iy < map->ny(); ++iy)
        for (int ix = 0; ix < map->nx(); ++ix) { lo = std::min(lo, map->at(ix, iy)); hi = std::max(hi, map->at(ix, iy)); }
    const float range = std::max(hi - lo, 1e-6f);

    auto heat = [](float t) {
        // blue -> green -> yellow -> red
        const juce::Colour stops[] = { juce::Colour(0xff2b4c7e), juce::Colour(0xff2e7d5b), juce::Colour(0xffb59a2a), juce::Colour(0xffa63d3d) };
        t = std::clamp(t, 0.0f, 1.0f) * 3.0f;
        const int i = std::min(2, (int) t);
        return stops[i].interpolatedWith(stops[i + 1], t - (float) i);
    };

    // Axis headers
    g.setFont(font(12.0f, true));
    g.setColour(colours::dim);
    g.drawText(map->x.name + " (" + map->x.unit + ")", juce::Rectangle<float>(headerW, 0, (float) getWidth() - headerW, 18), juce::Justification::centred);
    for (int ix = 0; ix < map->nx(); ++ix)
    {
        const auto r = cellRect(ix, 0);
        g.setColour(colours::text);
        g.drawText(fmt(map->x.points[(size_t) ix], 0), juce::Rectangle<float>(r.getX(), 18, r.getWidth(), 20), juce::Justification::centred);
    }
    if (!map->is1D())
    {
        g.setColour(colours::dim);
        g.drawText(map->y.unit, juce::Rectangle<float>(0, 18, headerW, 20), juce::Justification::centred);
    }

    const bool small = cellRect(0, 0).getWidth() < 46.0f;
    for (int iy = 0; iy < map->ny(); ++iy)
    {
        const auto r0 = cellRect(0, iy);
        if (!map->is1D())
        {
            g.setColour(colours::text);
            g.setFont(font(12.0f, true));
            g.drawText(fmt(map->y.points[(size_t) iy], 0), juce::Rectangle<float>(0, r0.getY(), headerW - 6, r0.getHeight()), juce::Justification::centredRight);
        }
        for (int ix = 0; ix < map->nx(); ++ix)
        {
            const auto r = cellRect(ix, iy);
            const float v = map->at(ix, iy);
            g.setColour(heat((v - lo) / range));
            g.fillRect(r.reduced(0.5f));

            const bool changed = std::abs(v - map->stock(ix, iy)) > map->step * 0.25f;
            if (changed)
            {
                g.setColour(juce::Colours::white);
                juce::Path tri;
                tri.addTriangle(r.getRight() - 7, r.getY() + 1, r.getRight() - 1, r.getY() + 1, r.getRight() - 1, r.getY() + 7);
                g.fillPath(tri);
            }
            g.setColour(juce::Colours::white.withAlpha(changed ? 1.0f : 0.85f));
            g.setFont(font(small ? 11.0f : 12.5f, changed));
            g.drawText(fmt(v, std::min(map->decimals, small ? 0 : 2)), r, juce::Justification::centred);
        }
    }

    // Selection
    {
        const auto a = cellRect(std::min(ax, bx), std::min(ay, by));
        const auto b = cellRect(std::max(ax, bx), std::max(ay, by));
        g.setColour(hasKeyboardFocus(false) ? colours::text : colours::dim);
        g.drawRect(a.getUnion(b), 2.0f);
    }

    // Live operating point
    if (opValid)
    {
        const auto c = cellRect(0, 0);
        const float px = c.getX() + (opX + 0.5f) * c.getWidth();
        const float py = c.getY() + (opY + 0.5f) * c.getHeight();
        g.setColour(colours::cyan);
        g.drawEllipse(px - 7, py - 7, 14, 14, 2.5f);
        g.setColour(colours::cyan.withAlpha(0.35f));
        g.drawHorizontalLine((int) py, c.getX(), (float) getWidth());
        g.drawVerticalLine((int) px, c.getY(), cellRect(0, map->ny() - 1).getBottom());
    }
}

void MapEditor::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    int ix, iy;
    if (!cellAt(e.position, ix, iy)) return;
    if (e.mods.isShiftDown()) { bx = ix; by = iy; }
    else { ax = bx = ix; ay = by = iy; }
    typing.clear();
    selectionChanged();
    repaint();
}

void MapEditor::mouseDrag(const juce::MouseEvent& e)
{
    int ix, iy;
    if (!cellAt(e.position, ix, iy)) return;
    if (ix != bx || iy != by) { bx = ix; by = iy; selectionChanged(); repaint(); }
}

bool MapEditor::keyPressed(const juce::KeyPress& k)
{
    if (map == nullptr) return false;
    const auto ch = k.getTextCharacter();
    const bool ctrl = k.getModifiers().isCommandDown();

    if ((ch >= '0' && ch <= '9') || ch == '.')
    {
        typing << juce::String::charToString(ch);
        selectionChanged();
        return true;
    }
    if (k.isKeyCode(juce::KeyPress::backspaceKey) && typing.isNotEmpty())
    {
        typing = typing.dropLastCharacters(1);
        selectionChanged();
        return true;
    }
    if (k.isKeyCode(juce::KeyPress::returnKey) && typing.isNotEmpty())
    {
        const float v = typing.getFloatValue();
        typing.clear();
        setSelection(v);
        return true;
    }
    if (k.isKeyCode(juce::KeyPress::escapeKey)) { typing.clear(); selectionChanged(); return true; }

    if (ch == '+' || ch == '=' || k.isKeyCode(juce::KeyPress::numberPadAdd))
    {
        if (ctrl) scaleSelection(5.0f); else stepSelection(1);
        return true;
    }
    if (ch == '-' || ch == '_' || k.isKeyCode(juce::KeyPress::numberPadSubtract))
    {
        if (ctrl) scaleSelection(-5.0f); else stepSelection(-1);
        return true;
    }

    int dx = 0, dy = 0;
    if (k.isKeyCode(juce::KeyPress::leftKey)) dx = -1;
    else if (k.isKeyCode(juce::KeyPress::rightKey)) dx = 1;
    else if (k.isKeyCode(juce::KeyPress::upKey)) dy = -1;
    else if (k.isKeyCode(juce::KeyPress::downKey)) dy = 1;
    if (dx != 0 || dy != 0)
    {
        bx = std::clamp(bx + dx, 0, map->nx() - 1);
        by = std::clamp(by + dy, 0, map->ny() - 1);
        if (!k.getModifiers().isShiftDown()) { ax = bx; ay = by; }
        selectionChanged();
        repaint();
        return true;
    }
    return false;
}

} // namespace ui
