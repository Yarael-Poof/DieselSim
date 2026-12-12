#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "core/Simulator.h"

#include <vector>

namespace ui {

namespace colours {
const juce::Colour background { 0xff15181d };
const juce::Colour panel      { 0xff1f242b };
const juce::Colour text       { 0xffd8dde4 };
const juce::Colour dim        { 0xff8a939e };
const juce::Colour accent     { 0xffff9b3d };
const juce::Colour cyan       { 0xff4fc3f7 };
const juce::Colour green      { 0xff7bd88f };
const juce::Colour warn       { 0xffffc857 };
const juce::Colour danger     { 0xffff5c5c };
} // namespace colours

juce::Font font(float size, bool bold = false);
// Number with a fixed count of decimals (juce::String(v, 0) would mean full precision).
juce::String fmt(float v, int decimals);

// Round analogue gauge with optional target marker.
class DialGauge : public juce::Component
{
public:
    DialGauge(juce::String title, juce::String unit, float minV, float maxV, float warnFrom, float majorStep, int decimals);
    void setValue(float v);
    void setTarget(float v, bool show);
    void setWarnFrom(float v) { warnFrom = v; repaint(); }
    void paint(juce::Graphics& g) override;

private:
    juce::String title, unit;
    float minV, maxV, warnFrom, majorStep;
    int decimals;
    float value = 0, target = 0;
    bool showTarget = false;
};

// Two-column live readout table.
class ReadoutPanel : public juce::Component
{
public:
    struct Row
    {
        juce::String name, value;
        juce::Colour colour = colours::text;
        bool heading = false;
    };
    void setRows(std::vector<Row> r);
    void paint(juce::Graphics& g) override;

private:
    std::vector<Row> rows;
};

class LevelMeter : public juce::Component
{
public:
    void setLevel(float rms);
    void paint(juce::Graphics& g) override;

private:
    float level = 0, peakHold = 0;
};

// Torque / power / boost vs rpm, with a stored baseline run for comparison.
class DynoPlot : public juce::Component
{
public:
    void addPoint(const ds::DynoPoint& p);
    void storeBaseline();
    void clear();
    bool hasRun() const { return !run.empty(); }
    void paint(juce::Graphics& g) override;

private:
    std::vector<ds::DynoPoint> run, baseline;
};

} // namespace ui
