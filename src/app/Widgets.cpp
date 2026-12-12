#include "Widgets.h"

#include <algorithm>
#include <cmath>

namespace ui {

juce::Font font(float size, bool bold)
{
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::String fmt(float v, int decimals)
{
    return decimals <= 0 ? juce::String(juce::roundToInt(v)) : juce::String(v, decimals);
}

// ---------------------------------------------------------------------------
DialGauge::DialGauge(juce::String t, juce::String u, float mn, float mx, float wf, float ms, int dec)
    : title(std::move(t)), unit(std::move(u)), minV(mn), maxV(mx), warnFrom(wf), majorStep(ms), decimals(dec)
{
}

void DialGauge::setValue(float v)
{
    if (std::abs(v - value) > (maxV - minV) * 1.0e-4f) { value = v; repaint(); }
}

void DialGauge::setTarget(float v, bool show)
{
    if (show != showTarget || std::abs(v - target) > (maxV - minV) * 1.0e-3f) { target = v; showTarget = show; repaint(); }
}

void DialGauge::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced(4.0f);
    g.setColour(colours::panel);
    g.fillRoundedRectangle(b, 8.0f);

    const float r = std::min(b.getWidth(), b.getHeight()) * 0.42f;
    const float cx = b.getCentreX(), cy = b.getY() + r + 22.0f;
    const float a0 = -2.35619f, a1 = 2.35619f;
    auto angleOf = [&](float v) { return a0 + (std::clamp(v, minV, maxV) - minV) / (maxV - minV) * (a1 - a0); };
    auto pointAt = [&](float a, float rad) { return juce::Point<float>(cx + rad * std::sin(a), cy - rad * std::cos(a)); };

    juce::Path arc;
    arc.addCentredArc(cx, cy, r, r, 0.0f, a0, a1, true);
    g.setColour(colours::dim.withAlpha(0.5f));
    g.strokePath(arc, juce::PathStrokeType(3.0f));

    if (warnFrom < maxV)
    {
        juce::Path w;
        w.addCentredArc(cx, cy, r, r, 0.0f, angleOf(warnFrom), a1, true);
        g.setColour(colours::danger);
        g.strokePath(w, juce::PathStrokeType(4.0f));
    }

    g.setFont(font(r * 0.14f));
    for (float v = minV; v <= maxV + 1e-3f; v += majorStep)
    {
        const float a = angleOf(v);
        g.setColour(colours::dim);
        g.drawLine(juce::Line<float>(pointAt(a, r * 0.86f), pointAt(a, r)), 1.5f);
        const auto p = pointAt(a, r * 0.68f);
        g.setColour(colours::text.withAlpha(0.8f));
        const float shown = std::abs(majorStep) >= 1000.0f ? v / 1000.0f : v;
        g.drawText(fmt(shown, std::abs(shown - std::round(shown)) > 1e-3f ? 1 : 0),
                   juce::Rectangle<float>(p.x - 20, p.y - 8, 40, 16), juce::Justification::centred);
    }

    if (showTarget)
    {
        const float a = angleOf(target);
        g.setColour(colours::cyan);
        g.drawLine(juce::Line<float>(pointAt(a, r * 0.78f), pointAt(a, r * 1.06f)), 3.0f);
    }

    const float a = angleOf(value);
    g.setColour(colours::accent);
    g.drawLine(juce::Line<float>(pointAt(a, -r * 0.1f), pointAt(a, r * 0.9f)), 3.0f);
    g.fillEllipse(cx - 5, cy - 5, 10, 10);

    g.setColour(colours::dim);
    g.setFont(font(13.0f));
    g.drawText(title, b.reduced(10.0f, 6.0f).removeFromTop(16.0f), juce::Justification::centredLeft);
    g.setColour(colours::text);
    g.setFont(font(18.0f, true));
    g.drawText(fmt(value, decimals) + " " + unit,
               juce::Rectangle<float>(cx - r, cy + r * 0.62f, 2 * r, 22), juce::Justification::centred);
}

// ---------------------------------------------------------------------------
void ReadoutPanel::setRows(std::vector<Row> r)
{
    rows = std::move(r);
    repaint();
}

void ReadoutPanel::paint(juce::Graphics& g)
{
    g.setColour(colours::panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);
    const float rowH = 15.5f;
    float y = 6.0f;
    const float w = (float) getWidth();
    for (const auto& r : rows)
    {
        if (r.heading)
        {
            y += 3.0f;
            g.setColour(colours::accent);
            g.setFont(font(12.0f, true));
            g.drawText(r.name.toUpperCase(), juce::Rectangle<float>(10, y, w - 20, rowH), juce::Justification::centredLeft);
        }
        else
        {
            g.setColour(colours::dim);
            g.setFont(font(12.5f));
            g.drawText(r.name, juce::Rectangle<float>(12, y, w * 0.5f, rowH), juce::Justification::centredLeft);
            g.setColour(r.colour);
            g.setFont(font(12.5f, true));
            g.drawText(r.value, juce::Rectangle<float>(w * 0.45f, y, w * 0.55f - 12, rowH), juce::Justification::centredRight);
        }
        y += rowH;
    }
}

// ---------------------------------------------------------------------------
void LevelMeter::setLevel(float rms)
{
    level = rms;
    peakHold = std::max(rms, peakHold * 0.95f);
    repaint();
}

void LevelMeter::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour(colours::background);
    g.fillRoundedRectangle(b, 3.0f);
    auto toFrac = [](float v) { return std::clamp((20.0f * std::log10(std::max(v, 1.0e-5f)) + 60.0f) / 60.0f, 0.0f, 1.0f); };
    const float f = toFrac(level);
    g.setColour(f > 0.9f ? colours::danger : (f > 0.75f ? colours::warn : colours::green));
    g.fillRoundedRectangle(b.withWidth(b.getWidth() * f), 3.0f);
    g.setColour(colours::text);
    const float px = b.getWidth() * toFrac(peakHold);
    g.drawVerticalLine((int) px, b.getY(), b.getBottom());
}

// ---------------------------------------------------------------------------
void DynoPlot::addPoint(const ds::DynoPoint& p)
{
    if (p.newRun) run.clear();
    run.push_back(p);
    repaint();
}

void DynoPlot::storeBaseline()
{
    baseline = run;
    repaint();
}

void DynoPlot::clear()
{
    run.clear();
    baseline.clear();
    repaint();
}

void DynoPlot::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
    auto area = getLocalBounds().toFloat().reduced(60.0f, 40.0f);
    area.removeFromTop(10.0f);

    auto peak = [](const std::vector<ds::DynoPoint>& v, bool power) {
        ds::DynoPoint best;
        for (const auto& p : v)
            if ((power ? p.powerKw : p.torque) > (power ? best.powerKw : best.torque)) best = p;
        return best;
    };
    const auto pt = peak(run, false), pp = peak(run, true), bt = peak(baseline, false), bp = peak(baseline, true);

    const float xMin = 1000.0f, xMax = 5000.0f;
    const float tMax = std::max(500.0f, std::ceil(std::max(pt.torque, bt.torque) * 1.2f / 100.0f) * 100.0f);
    const float psMax = std::max(250.0f, std::ceil(std::max(pp.powerKw, bp.powerKw) * 1.36f * 1.2f / 50.0f) * 50.0f);
    const float boostMax = 3.0f;

    auto X = [&](float rpm) { return area.getX() + (rpm - xMin) / (xMax - xMin) * area.getWidth(); };
    auto Yt = [&](float nm) { return area.getBottom() - nm / tMax * area.getHeight(); };
    auto Yp = [&](float ps) { return area.getBottom() - ps / psMax * area.getHeight(); };
    auto Yb = [&](float bar) { return area.getBottom() - bar / boostMax * area.getHeight(); };

    // Grid
    g.setFont(font(12.0f));
    for (float r = xMin; r <= xMax; r += 500.0f)
    {
        g.setColour(colours::panel);
        g.drawVerticalLine((int) X(r), area.getY(), area.getBottom());
        g.setColour(colours::dim);
        g.drawText(juce::String((int) r), juce::Rectangle<float>(X(r) - 25, area.getBottom() + 4, 50, 14), juce::Justification::centred);
    }
    for (int i = 0; i <= 5; ++i)
    {
        const float y = area.getBottom() - area.getHeight() * (float) i / 5.0f;
        g.setColour(colours::panel);
        g.drawHorizontalLine((int) y, area.getX(), area.getRight());
        g.setColour(colours::accent);
        g.drawText(juce::String((int) (tMax * (float) i / 5.0f)), juce::Rectangle<float>(area.getX() - 55, y - 7, 50, 14), juce::Justification::centredRight);
        g.setColour(colours::cyan);
        g.drawText(juce::String((int) (psMax * (float) i / 5.0f)), juce::Rectangle<float>(area.getRight() + 5, y - 7, 50, 14), juce::Justification::centredLeft);
    }
    g.setColour(colours::accent);
    g.drawText("Nm", juce::Rectangle<float>(area.getX() - 55, area.getY() - 24, 50, 14), juce::Justification::centredRight);
    g.setColour(colours::cyan);
    g.drawText("PS", juce::Rectangle<float>(area.getRight() + 5, area.getY() - 24, 50, 14), juce::Justification::centredLeft);
    g.setColour(colours::dim);
    g.drawText("rpm", juce::Rectangle<float>(area.getCentreX() - 25, area.getBottom() + 18, 50, 14), juce::Justification::centred);

    auto curve = [&](const std::vector<ds::DynoPoint>& v, int which, juce::Colour c, float alpha, bool dashed) {
        if (v.size() < 2) return;
        juce::Path p;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const float x = X(v[i].rpm);
            const float y = which == 0 ? Yt(v[i].torque) : (which == 1 ? Yp(v[i].powerKw * 1.3596f) : Yb(v[i].boostBar));
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        g.setColour(c.withAlpha(alpha));
        if (dashed)
        {
            juce::Path d;
            const float dashes[] = { 6.0f, 4.0f };
            juce::PathStrokeType(1.5f).createDashedStroke(d, p, dashes, 2);
            g.fillPath(d);
        }
        else
        {
            g.strokePath(p, juce::PathStrokeType(2.5f));
        }
    };
    curve(baseline, 0, colours::accent, 0.35f, false);
    curve(baseline, 1, colours::cyan, 0.35f, false);
    curve(baseline, 2, colours::green, 0.3f, true);
    curve(run, 0, colours::accent, 1.0f, false);
    curve(run, 1, colours::cyan, 1.0f, false);
    curve(run, 2, colours::green, 0.9f, true);

    // Summary
    g.setFont(font(14.0f, true));
    juce::String s;
    if (!run.empty())
        s << "Peak " << fmt(pt.torque, 0) << " Nm @ " << (int) pt.rpm << "   "
          << fmt(pp.powerKw * 1.3596f, 0) << " PS (" << fmt(pp.powerKw, 0) << " kW) @ " << (int) pp.rpm;
    else
        s << "No run yet: start the engine and press Run sweep.";
    if (!baseline.empty())
        s << "      baseline " << fmt(bt.torque, 0) << " Nm / " << fmt(bp.powerKw * 1.3596f, 0) << " PS";
    g.setColour(colours::text);
    g.drawText(s, getLocalBounds().toFloat().reduced(60.0f, 8.0f).removeFromTop(20.0f), juce::Justification::centredLeft);
    g.setFont(font(12.0f));
    g.setColour(colours::green);
    g.drawText("dashed: boost (0-3 bar)", getLocalBounds().toFloat().reduced(60.0f, 8.0f).removeFromTop(20.0f), juce::Justification::centredRight);
}

} // namespace ui
