#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "core/Tune.h"

namespace ui {

// Grid editor for a Map2D, in the style of ECU tuning tools.
//   click / drag / shift-click: select cells      arrows (+shift): move / extend selection
//   + / -: step selected cells                    type a number + Enter: set selected cells
//   Ctrl + / Ctrl -: +/- 5 %                       Esc: cancel typing
class MapEditor : public juce::Component
{
public:
    MapEditor();
    void setMap(ds::Map2D* m);
    ds::Map2D* getMap() const { return map; }

    // Live operating point in axis units (x = column axis, y = row axis).
    void setOperatingPoint(float x, float y, bool valid);

    void stepSelection(int steps);
    void scaleSelection(float percent);
    void setSelection(float value);
    void resetSelectionToStock();
    juce::String selectionInfo() const;

    std::function<void()> onSelectionChanged;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;

private:
    juce::Rectangle<float> cellRect(int ix, int iy) const;
    bool cellAt(juce::Point<float> p, int& ix, int& iy) const;
    template <typename F> void forSelection(F&& f);
    void selectionChanged();

    ds::Map2D* map = nullptr;
    int ax = 0, ay = 0, bx = 0, by = 0; // selection anchor and corner
    float opX = 0, opY = 0;
    bool opValid = false;
    juce::String typing;
    static constexpr float headerW = 64.0f, headerH = 40.0f;
};

} // namespace ui
