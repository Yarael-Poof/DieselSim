#include "MainComponent.h"

#include <algorithm>
#include <cmath>

using namespace ui;

namespace {
void styleLabel(juce::Label& l, float size = 13.0f)
{
    l.setFont(font(size));
    l.setColour(juce::Label::textColourId, colours::dim);
}

void noFocus(juce::Button& b) { b.setWantsKeyboardFocus(false); b.setMouseClickGrabsKeyboardFocus(false); }
} // namespace

// =============================================================================
// Maps tab
// =============================================================================
class MapsPage : public juce::Component
{
public:
    explicit MapsPage(ds::Tune& t) : tune(t)
    {
        int id = 1;
        for (auto* m : tune.maps) mapBox.addItem(m->name + "  [" + m->unit + "]", id++);
        mapBox.onChange = [this] { selectMap(mapBox.getSelectedId() - 1); };
        addAndMakeVisible(mapBox);

        description.setFont(font(13.0f));
        description.setColour(juce::Label::textColourId, colours::text);
        description.setJustificationType(juce::Justification::topLeft);
        addAndMakeVisible(description);

        info.setFont(font(13.0f, true));
        info.setColour(juce::Label::textColourId, colours::cyan);
        addAndMakeVisible(info);

        help.setFont(font(12.0f));
        help.setColour(juce::Label::textColourId, colours::dim);
        help.setText("Click/drag to select, Shift+arrows to extend.  + / - step,  Ctrl + / Ctrl - = 5 %,  "
                     "type a number + Enter to set.  Cyan circle = live operating point.  White corner = changed from stock.",
                     juce::dontSendNotification);
        addAndMakeVisible(help);

        editor.onSelectionChanged = [this] { info.setText(editor.selectionInfo(), juce::dontSendNotification); };
        addAndMakeVisible(editor);

        auto button = [this](juce::TextButton& b, std::function<void()> f) {
            b.onClick = std::move(f);
            noFocus(b);
            addAndMakeVisible(b);
        };
        button(plusStep, [this] { editor.stepSelection(1); });
        button(minusStep, [this] { editor.stepSelection(-1); });
        button(plusPct, [this] { editor.scaleSelection(5.0f); });
        button(minusPct, [this] { editor.scaleSelection(-5.0f); });
        button(resetSel, [this] { editor.resetSelectionToStock(); });
        button(resetMap, [this] {
            if (auto* m = editor.getMap()) { m->resetToStock(); editor.repaint(); }
        });

        mapBox.setSelectedId(1);
    }

    void selectMap(int index)
    {
        if (index < 0 || index >= (int) tune.maps.size()) return;
        auto* m = tune.maps[(size_t) index];
        editor.setMap(m);
        description.setText(m->description, juce::dontSendNotification);
    }

    void updateLive(const ds::TelemetryFrame& f)
    {
        auto* m = editor.getMap();
        if (m == nullptr) return;
        float y = 0.0f;
        if (m->y.name == "Pedal") y = f.pedal;
        else if (m->y.name == "Air mass") y = f.eng.mafMg;
        else if (m->y.name == "Injection qty") y = f.ecu.iqMain;
        editor.setOperatingPoint(f.eng.rpm, y, f.eng.rpm > 1.0f);
    }

    void refresh() { editor.repaint(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        auto top = r.removeFromTop(28);
        mapBox.setBounds(top.removeFromLeft(320));
        top.removeFromLeft(10);
        description.setBounds(top);
        r.removeFromTop(6);
        auto bottom = r.removeFromBottom(54);
        auto buttons = bottom.removeFromTop(28);
        for (auto* b : { &plusStep, &minusStep, &plusPct, &minusPct, &resetSel, &resetMap })
        {
            b->setBounds(buttons.removeFromLeft(118));
            buttons.removeFromLeft(6);
        }
        help.setBounds(bottom);
        info.setBounds(r.removeFromBottom(24));
        editor.setBounds(r);
    }

private:
    ds::Tune& tune;
    juce::ComboBox mapBox;
    juce::Label description, info, help;
    MapEditor editor;
    juce::TextButton plusStep { "+ step" }, minusStep { "- step" }, plusPct { "+5 %" }, minusPct { "-5 %" },
                     resetSel { "Selection to stock" }, resetMap { "Whole map to stock" };
};

// =============================================================================
// Parameters tab
// =============================================================================
class ParamsPage : public juce::Component
{
public:
    explicit ParamsPage(ds::Tune& t) : tune(t)
    {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        addAndMakeVisible(viewport);

        std::string lastGroup;
        for (auto* p : tune.params)
        {
            auto row = std::make_unique<Row>();
            row->param = p;
            if (p->group != lastGroup)
            {
                row->heading = std::make_unique<juce::Label>(juce::String(), juce::String(p->group).toUpperCase());
                row->heading->setFont(font(13.0f, true));
                row->heading->setColour(juce::Label::textColourId, colours::accent);
                content.addAndMakeVisible(*row->heading);
                lastGroup = p->group;
            }
            row->name.setText(p->name, juce::dontSendNotification);
            row->name.setTooltip(p->description);
            row->name.setFont(font(13.0f));
            row->name.setColour(juce::Label::textColourId, colours::text);
            content.addAndMakeVisible(row->name);
            row->desc.setText(p->description, juce::dontSendNotification);
            row->desc.setFont(font(12.0f));
            row->desc.setColour(juce::Label::textColourId, colours::dim);
            content.addAndMakeVisible(row->desc);

            if (!p->choices.empty())
            {
                row->combo = std::make_unique<juce::ComboBox>();
                for (size_t i = 0; i < p->choices.size(); ++i) row->combo->addItem(p->choices[i], (int) i + 1);
                row->combo->onChange = [p, c = row->combo.get()] { p->set((float) (c->getSelectedId() - 1)); };
                content.addAndMakeVisible(*row->combo);
            }
            else
            {
                row->slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                row->slider->setRange(p->minV, p->maxV, p->step);
                row->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 80, 20);
                row->slider->setTextValueSuffix(p->unit.empty() ? "" : " " + p->unit);
                row->slider->setDoubleClickReturnValue(true, p->def);
                row->slider->onValueChange = [p, s = row->slider.get()] { p->set((float) s->getValue()); };
                content.addAndMakeVisible(*row->slider);
            }
            rows.push_back(std::move(row));
        }
        refresh();
    }

    void refresh()
    {
        for (auto& r : rows)
        {
            if (r->combo) r->combo->setSelectedId(r->param->choice() + 1, juce::dontSendNotification);
            if (r->slider)
            {
                r->slider->setValue(r->param->get(), juce::dontSendNotification);
                r->slider->setDoubleClickReturnValue(true, r->param->def); // stock value differs per engine
            }
        }
    }

    void resized() override
    {
        viewport.setBounds(getLocalBounds().reduced(6));
        const int w = viewport.getWidth() - viewport.getScrollBarThickness() - 4;
        int y = 4;
        for (auto& r : rows)
        {
            if (r->heading) { y += 8; r->heading->setBounds(6, y, w - 12, 22); y += 24; }
            r->name.setBounds(10, y, 230, 24);
            const juce::Rectangle<int> ctl(245, y, 330, 24);
            if (r->slider) r->slider->setBounds(ctl);
            if (r->combo) r->combo->setBounds(ctl.withWidth(160));
            r->desc.setBounds(590, y, std::max(100, w - 596), 24);
            y += 28;
        }
        content.setSize(w, y + 10);
    }

private:
    struct Row
    {
        ds::Param* param = nullptr;
        std::unique_ptr<juce::Label> heading;
        juce::Label name, desc;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
    };
    ds::Tune& tune;
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<Row>> rows;
};

// =============================================================================
// Mixer tab
// =============================================================================
class MixerPage : public juce::Component
{
public:
    explicit MixerPage(ds::EngineSound& s) : sound(s)
    {
        for (int k = 0; k < ds::kNumComponents; ++k)
        {
            auto& r = rows[(size_t) k];
            r.name.setText(ds::EngineSound::componentName(k), juce::dontSendNotification);
            r.name.setFont(font(14.0f));
            r.name.setColour(juce::Label::textColourId, colours::text);
            addAndMakeVisible(r.name);

            r.gain.setSliderStyle(juce::Slider::LinearHorizontal);
            r.gain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 20);
            r.gain.setRange(0.0, 3.0, 0.01);
            r.gain.setValue(1.0, juce::dontSendNotification);
            r.gain.setDoubleClickReturnValue(true, 1.0);
            r.gain.onValueChange = [this, k] { sound.gain[k].store((float) rows[(size_t) k].gain.getValue()); };
            addAndMakeVisible(r.gain);

            r.mute.onClick = [this, k] { sound.mute[k].store(rows[(size_t) k].mute.getToggleState()); };
            r.solo.onClick = [this, k] { sound.solo[k].store(rows[(size_t) k].solo.getToggleState()); };
            noFocus(r.mute);
            noFocus(r.solo);
            addAndMakeVisible(r.mute);
            addAndMakeVisible(r.solo);
            addAndMakeVisible(r.meter);
        }
        note.setFont(font(12.0f));
        note.setColour(juce::Label::textColourId, colours::dim);
        note.setJustificationType(juce::Justification::topLeft);
        note.setText("Every component is synthesised live from the simulated crank angle and engine state: "
                     "combustion knock excites engine-block resonances, exhaust blowdown pulses travel through the turbine, "
                     "DPF, pipe and silencer, the turbo whistle follows the simulated shaft speed, injector solenoids click on "
                     "opening and closing, and so on. Solo a component to study it. Meters show each component before the "
                     "listener position is applied.",
                     juce::dontSendNotification);
        addAndMakeVisible(note);
    }

    void updateMeters()
    {
        for (int k = 0; k < ds::kNumComponents; ++k) rows[(size_t) k].meter.setLevel(sound.level[k].load());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(14);
        for (auto& row : rows)
        {
            auto line = r.removeFromTop(30);
            row.name.setBounds(line.removeFromLeft(190));
            row.gain.setBounds(line.removeFromLeft(320));
            line.removeFromLeft(8);
            row.mute.setBounds(line.removeFromLeft(70));
            row.solo.setBounds(line.removeFromLeft(70));
            line.removeFromLeft(10);
            row.meter.setBounds(line.removeFromLeft(260).reduced(0, 8));
            r.removeFromTop(4);
        }
        r.removeFromTop(10);
        note.setBounds(r.removeFromTop(80).withWidth(std::min(r.getWidth(), 900)));
    }

private:
    struct Row
    {
        juce::Label name;
        juce::Slider gain;
        juce::ToggleButton mute { "Mute" }, solo { "Solo" };
        LevelMeter meter;
    };
    ds::EngineSound& sound;
    std::array<Row, ds::kNumComponents> rows;
    juce::Label note;
};

// =============================================================================
// Dyno tab
// =============================================================================
class DynoPage : public juce::Component
{
public:
    explicit DynoPage(ds::Simulator& s) : sim(s)
    {
        runButton.onClick = [this] { sim.cmdStartSweep.fetch_add(1); };
        baselineButton.onClick = [this] { plot.storeBaseline(); };
        clearButton.onClick = [this] { plot.clear(); };
        for (auto* b : { &runButton, &baselineButton, &clearButton }) { noFocus(*b); addAndMakeVisible(*b); }

        auto setup = [this](juce::Slider& sl, juce::Label& l, double mn, double mx, double st, double v, std::atomic<float>& target) {
            sl.setSliderStyle(juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 20);
            sl.setRange(mn, mx, st);
            sl.setValue(v, juce::dontSendNotification);
            sl.onValueChange = [&target, &sl] { target.store((float) sl.getValue()); };
            styleLabel(l);
            addAndMakeVisible(sl);
            addAndMakeVisible(l);
        };
        setup(startRpm, startLabel, 1000, 2500, 50, sim.sweepStartRpm.load(), sim.sweepStartRpm);
        setup(endRpm, endLabel, 3000, 5200, 50, sim.sweepEndRpm.load(), sim.sweepEndRpm);
        setup(rate, rateLabel, 100, 1000, 10, sim.sweepRate.load(), sim.sweepRate);
        addAndMakeVisible(plot);
    }

    void pollPoints()
    {
        ds::DynoPoint p;
        while (sim.dynoPoints.pop(p)) plot.addPoint(p);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        auto bar = r.removeFromTop(30);
        runButton.setBounds(bar.removeFromLeft(130));
        bar.removeFromLeft(6);
        baselineButton.setBounds(bar.removeFromLeft(150));
        bar.removeFromLeft(6);
        clearButton.setBounds(bar.removeFromLeft(90));
        bar.removeFromLeft(16);
        for (auto [l, s] : { std::pair { &startLabel, &startRpm }, std::pair { &endLabel, &endRpm }, std::pair { &rateLabel, &rate } })
        {
            l->setBounds(bar.removeFromLeft(70));
            s->setBounds(bar.removeFromLeft(190));
            bar.removeFromLeft(8);
        }
        r.removeFromTop(8);
        plot.setBounds(r);
    }

private:
    ds::Simulator& sim;
    DynoPlot plot;
    juce::TextButton runButton { "Run sweep" }, baselineButton { "Store as baseline" }, clearButton { "Clear" };
    juce::Slider startRpm, endRpm, rate;
    juce::Label startLabel { {}, "From rpm" }, endLabel { {}, "To rpm" }, rateLabel { {}, "rpm/s" };
};

// =============================================================================
// Main component
// =============================================================================
MainComponent::MainComponent()
{
    juce::LookAndFeel::getDefaultLookAndFeel().setColour(juce::ResizableWindow::backgroundColourId, colours::background);

    // ---- Top bar
    ignitionButton.setClickingTogglesState(true);
    ignitionButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff2e7d5b));
    ignitionButton.onClick = [this] {
        sim.ignition = ignitionButton.getToggleState();
        if (!ignitionButton.getToggleState()) sim.starter = false;
    };
    startButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7a3b1d));
    startButton.onStateChange = [this] { sim.starter = startButton.isDown() && ignitionButton.getToggleState(); };

    loadBox.addItem("Free rev (neutral)", 1);
    loadBox.addItem("Dyno: hold rpm", 2);
    loadBox.setSelectedId(1, juce::dontSendNotification);
    loadBox.onChange = [this] { sim.loadMode = loadBox.getSelectedId() == 2 ? (int) ds::LoadMode::DynoHold : (int) ds::LoadMode::Free; };

    dynoRpm.setSliderStyle(juce::Slider::LinearHorizontal);
    dynoRpm.setTextBoxStyle(juce::Slider::TextBoxRight, false, 55, 20);
    dynoRpm.setRange(1000, 4800, 50);
    dynoRpm.setValue(2000, juce::dontSendNotification);
    dynoRpm.onValueChange = [this] { sim.dynoTargetRpm = (float) dynoRpm.getValue(); };

    listenerBox.addItem("Engine bay", 1);
    listenerBox.addItem("Behind the tailpipe", 2);
    listenerBox.addItem("In the cabin", 3);
    listenerBox.setSelectedId(1, juce::dontSendNotification);
    listenerBox.onChange = [this] { sound.listener = listenerBox.getSelectedId() - 1; };

    masterVol.setSliderStyle(juce::Slider::LinearHorizontal);
    masterVol.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    masterVol.setRange(0.0, 1.5, 0.01);
    masterVol.setValue(sound.master.load(), juce::dontSendNotification);
    masterVol.onValueChange = [this] { sound.master = (float) masterVol.getValue(); };

    clearFaultsButton.onClick = [this] { sim.cmdClearFaults.fetch_add(1); };
    audioButton.onClick = [this] { showAudioSettings(); };
    saveButton.onClick = [this] { saveTune(); };
    loadButton.onClick = [this] { loadTune(); };
    stockButton.onClick = [this] { tune.resetAllToStock(); refreshAllPages(); };

    for (auto* l : { &loadLabel, &dynoLabel, &listenLabel, &volLabel }) styleLabel(*l);
    for (auto* b : { &ignitionButton, &startButton, &clearFaultsButton, &audioButton, &saveButton, &loadButton, &stockButton })
    {
        noFocus(*b);
        addAndMakeVisible(*b);
    }
    for (juce::Component* c : { (juce::Component*) &loadBox, (juce::Component*) &listenerBox, (juce::Component*) &dynoRpm,
                                (juce::Component*) &masterVol, (juce::Component*) &loadLabel, (juce::Component*) &dynoLabel,
                                (juce::Component*) &listenLabel, (juce::Component*) &volLabel })
        addAndMakeVisible(c);

    // ---- Left column
    for (int i = 0; i < ds::engineCount(); ++i) engineBox.addItem(ds::engineSpec(i).name, i + 1);
    engineBox.setSelectedId(tune.engineIndex() + 1, juce::dontSendNotification);
    engineBox.setTooltip("Swapping the engine switches the ignition off and loads that engine's stock calibration.");
    engineBox.onChange = [this] { selectEngine(engineBox.getSelectedId() - 1); };
    styleLabel(engineLabel);
    addAndMakeVisible(engineBox);
    addAndMakeVisible(engineLabel);

    pedal.setSliderStyle(juce::Slider::LinearBarVertical);
    pedal.setRange(0.0, 100.0, 1.0);
    pedal.setTextBoxStyle(juce::Slider::TextBoxBelow, true, 50, 20);
    pedal.setColour(juce::Slider::trackColourId, colours::accent.withAlpha(0.8f));
    pedal.setWantsKeyboardFocus(false);
    addAndMakeVisible(pedal);
    styleLabel(pedalLabel, 11.0f);
    pedalLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(pedalLabel);
    for (juce::Component* c : { (juce::Component*) &tacho, (juce::Component*) &boostGauge, (juce::Component*) &railGauge,
                                (juce::Component*) &turboGauge, (juce::Component*) &readouts })
        addAndMakeVisible(c);

    // ---- Tabs
    mapsPage = std::make_unique<MapsPage>(tune);
    paramsPage = std::make_unique<ParamsPage>(tune);
    mixerPage = std::make_unique<MixerPage>(sound);
    dynoPage = std::make_unique<DynoPage>(sim);
    const auto tabColour = colours::panel;
    tabs.addTab("Maps", tabColour, mapsPage.get(), false);
    tabs.addTab("Parameters & hardware", tabColour, paramsPage.get(), false);
    tabs.addTab("Sound mixer", tabColour, mixerPage.get(), false);
    tabs.addTab("Dyno", tabColour, dynoPage.get(), false);
    tabs.setTabBarDepth(32);
    addAndMakeVisible(tabs);

    // Fit the window to the screen's usable area (high-DPI displays have fewer logical pixels).
    auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
    setSize(std::min(1560, area.getWidth() - 40), std::min(960, area.getHeight() - 60));
    setAudioChannels(0, 2);
    startTimerHz(30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    shutdownAudio();
    tabs.clearTabs();
}

void MainComponent::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
    sound.prepare(sampleRate);
    scratch.assign((size_t) std::max(samplesPerBlockExpected, 512) * 2, 0.0f);
}

void MainComponent::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    auto* buffer = info.buffer;
    const int numCh = buffer->getNumChannels();
    int done = 0;
    while (done < info.numSamples)
    {
        const int n = std::min(info.numSamples - done, (int) scratch.size() / 2);
        float* l = scratch.data();
        float* r = scratch.data() + scratch.size() / 2;
        sound.render(l, r, n);
        if (numCh > 0) buffer->copyFrom(0, info.startSample + done, l, n);
        if (numCh > 1) buffer->copyFrom(1, info.startSample + done, r, n);
        for (int ch = 2; ch < numCh; ++ch) buffer->clear(ch, info.startSample + done, n);
        done += n;
    }
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
    g.setColour(colours::panel);
    g.fillRect(getLocalBounds().removeFromTop(48));
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop(48).reduced(8, 9);
    auto place = [&top](juce::Component& c, int w) { c.setBounds(top.removeFromLeft(w)); top.removeFromLeft(6); };
    place(ignitionButton, 90);
    place(startButton, 110);
    top.removeFromLeft(10);
    place(loadLabel, 36);
    place(loadBox, 150);
    place(dynoLabel, 64);
    place(dynoRpm, 160);
    top.removeFromLeft(10);
    place(listenLabel, 44);
    place(listenerBox, 150);
    place(volLabel, 52);
    place(masterVol, 100);
    stockButton.setBounds(top.removeFromRight(110));
    top.removeFromRight(6);
    saveButton.setBounds(top.removeFromRight(86));
    top.removeFromRight(6);
    loadButton.setBounds(top.removeFromRight(86));
    top.removeFromRight(6);
    audioButton.setBounds(top.removeFromRight(76));

    auto left = r.removeFromLeft(470).reduced(8);
    {
        auto engineRow = left.removeFromTop(26);
        engineLabel.setBounds(engineRow.removeFromLeft(56));
        engineBox.setBounds(engineRow);
        left.removeFromTop(6);
    }
    auto pedalArea = left.removeFromLeft(62);
    pedalLabel.setBounds(pedalArea.removeFromBottom(40));
    pedal.setBounds(pedalArea.reduced(6, 0));
    left.removeFromLeft(6);
    auto gauges = left.removeFromTop(std::min(330, left.getHeight() / 2 - 40));
    auto row1 = gauges.removeFromTop(gauges.getHeight() / 2);
    tacho.setBounds(row1.removeFromLeft(row1.getWidth() / 2));
    boostGauge.setBounds(row1);
    railGauge.setBounds(gauges.removeFromLeft(gauges.getWidth() / 2));
    turboGauge.setBounds(gauges);
    left.removeFromTop(6);
    clearFaultsButton.setBounds(left.removeFromBottom(28).removeFromRight(140));
    left.removeFromBottom(4);
    readouts.setBounds(left);

    tabs.setBounds(r.reduced(4, 8));
}

void MainComponent::handleCommandLine(const juce::String& cmd)
{
    if (cmd.contains("--autostart"))
    {
        ignitionButton.setToggleState(true, juce::sendNotification);
        autoStartTicks = 0;
    }
    const auto volArg = cmd.fromFirstOccurrenceOf("--volume=", false, false).upToFirstOccurrenceOf(" ", false, false);
    if (volArg.isNotEmpty()) masterVol.setValue(volArg.getDoubleValue(), juce::sendNotificationSync);
    const auto tabArg = cmd.fromFirstOccurrenceOf("--tab=", false, false).upToFirstOccurrenceOf(" ", false, false);
    if (tabArg.isNotEmpty()) tabs.setCurrentTabIndex(juce::jlimit(0, tabs.getNumTabs() - 1, tabArg.getIntValue()));

    // --engine=<index or id>, applied before --autostart so the chosen engine is the one cranked.
    const auto engineArg = cmd.fromFirstOccurrenceOf("--engine=", false, false).upToFirstOccurrenceOf(" ", false, false);
    if (engineArg.isNotEmpty())
    {
        int idx = ds::engineIndexById(engineArg.toStdString());
        if (idx < 0 && engineArg.containsOnly("0123456789")) idx = engineArg.getIntValue();
        if (idx >= 0 && idx < ds::engineCount())
        {
            const bool autoStart = autoStartTicks >= 0;
            selectEngine(idx);
            if (autoStart)
            {
                ignitionButton.setToggleState(true, juce::sendNotification);
                autoStartTicks = 0;
            }
        }
    }
}

void MainComponent::selectEngine(int index)
{
    if (index < 0 || index >= ds::engineCount()) return;
    engineBox.setSelectedId(index + 1, juce::dontSendNotification);
    if (index == tune.engineIndex()) return;

    // Engine swap happens with the key out.
    ignitionButton.setToggleState(false, juce::sendNotification);
    sim.starter = false;
    autoStartTicks = -1;

    tune.applyEngine(index); // the simulator and sound engine pick this up and restart
    const auto& spec = tune.spec();
    tacho.setWarnFrom(spec.tachoRedline);
    dynoRpm.setRange(1000, spec.revLimit, 50);
    refreshAllPages();
}

void MainComponent::timerCallback()
{
    if (autoStartTicks >= 0)
    {
        ++autoStartTicks; // 30 ticks per second: prime for 1.5 s, then crank until it runs
        sim.starter = autoStartTicks > 45;
        if (autoStartTicks > 45 && lastRpm > 650.0f) { sim.starter = false; autoStartTicks = -1; }
        if (autoStartTicks > 300) { sim.starter = false; autoStartTicks = -1; }
    }
    // Space bar floors the pedal while held, wherever keyboard focus is.
    const bool floorIt = juce::Process::isForegroundProcess() && juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey);
    sim.pedal = floorIt ? 100.0f : (float) pedal.getValue();
    if (!ignitionButton.getToggleState()) sim.starter = false;

    ds::TelemetryFrame f;
    if (!sim.readTelemetry(f)) return;
    lastRpm = f.eng.rpm;

    tacho.setValue(f.eng.rpm);
    boostGauge.setValue(f.eng.pIm - 1.013f);
    boostGauge.setTarget(f.ecu.boostTarget / 1000.0f - 1.013f, f.ecu.running);
    railGauge.setValue(f.eng.railBar);
    railGauge.setTarget(f.ecu.railTarget, f.ecu.running);
    turboGauge.setValue(f.eng.turboRpm / 1000.0f);

    if (f.loadMode != (int) ds::LoadMode::DynoSweep)
        loadBox.setSelectedId(f.loadMode == (int) ds::LoadMode::DynoHold ? 2 : 1, juce::dontSendNotification);

    updateReadouts(f);
    if (tabs.getCurrentTabIndex() == 0) mapsPage->updateLive(f);
    if (tabs.getCurrentTabIndex() == 2) mixerPage->updateMeters();
    dynoPage->pollPoints();
}

void MainComponent::updateReadouts(const ds::TelemetryFrame& f)
{
    using Row = ReadoutPanel::Row;
    const auto& s = f.eng;
    const auto& e = f.ecu;
    const float torque = f.loadMode == 0 ? s.tBrake : f.dynoTorque;
    const float kw = torque * s.rpm * 2.0f * 3.14159265f / 60.0f / 1000.0f;
    const float egtC = s.egtK - 273.15f;
    auto num = [](float v, int d) { return fmt(v, d); };
    auto col = [](bool bad, bool warnOnly = false) { return bad ? (warnOnly ? colours::warn : colours::danger) : colours::text; };

    juce::String state = !sim.ignition.load() ? "Ignition off" : (e.running ? "Running" : (s.cranking ? "Cranking" : "Ignition on"));
    juce::String load = f.loadMode == 0 ? "Free rev" : (f.loadMode == 1 ? "Dyno hold " + num(f.dynoTargetRpm, 0)
                                                                         : (f.sweepPhase == 1 ? "Sweep: settling" : "Sweep " + num(f.dynoTargetRpm, 0)));
    juce::String faults;
    if (e.faults & ds::FaultOverboost) faults << "P0234 overboost  ";
    if (e.faults & ds::FaultRailLow) faults << "P0087 rail low  ";
    if (e.faults & ds::FaultOverrev) faults << "P0219 overrev";
    if (faults.isEmpty()) faults = "none";

    std::vector<Row> rows {
        { "Engine", {}, {}, true },
        { "Type", juce::String(sim.tune.spec().name) },
        { "State", state + (e.limp ? "  (LIMP)" : ""), e.limp ? colours::danger : colours::text },
        { "Load", load },
        { "Faults", faults, col(e.faults != 0) },
        { "Torque / power", num(torque, 0) + " Nm  " + num(kw * 1.3596f, 0) + " PS" },
        { "Peak cylinder pressure", num(s.pMax, 0) + " bar", col(s.pMax > 190.0f) },
        { "EGT pre-turbine", num(egtC, 0) + " C", col(egtC > 800.0f) },
        { "Smoke opacity", num(s.smoke, 0) + " %", col(s.smoke > 25.0f, true) },
        { "Fuel", {}, {}, true },
        { "Active limiter", ds::limiterName(e.limiter), e.limiter == ds::Limiter::Limp ? colours::danger : colours::cyan },
        { "IQ driver / smoke / torque", num(e.iqDriver, 1) + " / " + num(e.iqSmoke, 1) + " / " + num(e.iqTorque, 1) },
        { "IQ injected", num(s.iqActual, 1) + " mg/str" },
        { "SOI / duration", num(e.soiDeg, 1) + " deg  " + num(e.mainDurUs, 0) + " us (" + num(e.mainDurDeg, 1) + " deg)" },
        { "Pilot", e.pilotOn ? num(s.iqPilot, 1) + " mg, " + num(e.pilotSepDeg, 1) + " deg before" : "off" },
        { "Rail actual / target", num(s.railBar, 0) + " / " + num(e.railTarget, 0) + " bar", col(e.railTarget - s.railBar > 300.0f, true) },
        { "Combustion", {}, {}, true },
        { "Lambda", num(s.lambda, 2), col(s.lambda < 1.15f, true) },
        { "Ign. delay / CA50 / premix", num(s.idDeg, 1) + " / " + num(s.ca50, 1) + " deg / " + num(s.premix * 100.0f, 0) + " %" },
        { "Air", {}, {}, true },
        { "MAF", num(s.mafMg, 0) + " mg/str  " + num(s.airKgS * 1000.0f, 0) + " g/s" },
        { "Boost actual / target", num(s.pIm * 1000.0f, 0) + " / " + num(e.boostTarget, 0) + " mbar" },
        { "Actuator duty", num(s.actuatorDuty * 100.0f, 0) + " %   " + (sim.tune.turboType->choice() == 0 ? "vanes " + num(s.vaneClose * 100.0f, 0) + " % closed"
                                                                                                     : "wastegate " + num(s.wgOpen * 100.0f, 0) + " % open") },
        { "Exhaust backpressure", num(s.pExh, 2) + " bar abs" },
        { "Compressor surge", s.surge > 0.01f ? num(s.surge * 100.0f, 0) + " %" : "-", col(s.surge > 0.01f, true) },
        { "EGR", num(s.egrFrac * 100.0f, 0) + " %" },
    };
    readouts.setRows(std::move(rows));
}

// =============================================================================
// Tune files
// =============================================================================
void MainComponent::saveTune()
{
    chooser = std::make_unique<juce::FileChooser>("Save tune", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.dtune");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc) {
                             auto file = fc.getResult();
                             if (file == juce::File()) return;
                             file = file.withFileExtension("dtune");

                             auto root = new juce::DynamicObject();
                             root->setProperty("format", "DieselSim tune");
                             root->setProperty("version", 2);
                             root->setProperty("engine", juce::String(tune.spec().id));
                             auto params = new juce::DynamicObject();
                             for (auto* p : tune.params) params->setProperty(juce::Identifier(p->id), p->get());
                             root->setProperty("params", juce::var(params));
                             auto maps = new juce::DynamicObject();
                             for (auto* m : tune.maps)
                             {
                                 juce::Array<juce::var> rowsArr;
                                 for (int iy = 0; iy < m->ny(); ++iy)
                                 {
                                     juce::Array<juce::var> row;
                                     for (int ix = 0; ix < m->nx(); ++ix) row.add(m->at(ix, iy));
                                     rowsArr.add(row);
                                 }
                                 maps->setProperty(juce::Identifier(m->id), rowsArr);
                             }
                             root->setProperty("maps", juce::var(maps));
                             file.replaceWithText(juce::JSON::toString(juce::var(root)));
                         });
}

void MainComponent::loadTune()
{
    chooser = std::make_unique<juce::FileChooser>("Load tune", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.dtune");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             const auto file = fc.getResult();
                             if (!file.existsAsFile()) return;
                             const auto json = juce::JSON::parse(file);
                             if (json.getProperty("format", {}).toString() != "DieselSim tune")
                             {
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Load tune",
                                                                        "That file is not a DieselSim tune.");
                                 return;
                             }
                             // Version 1 files predate engine selection: they are 2.0 TDI tunes.
                             const auto engineId = json.getProperty("engine", juce::String(ds::engineSpec(0).id)).toString();
                             const int engineIdx = ds::engineIndexById(engineId.toStdString());
                             if (engineIdx < 0)
                             {
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Load tune",
                                                                        "That tune is for an engine this version doesn't know (" + engineId + ").");
                                 return;
                             }
                             selectEngine(engineIdx); // loads that engine's stock values first
                             const auto params = json.getProperty("params", {});
                             for (auto* p : tune.params)
                                 if (params.hasProperty(juce::Identifier(p->id)))
                                     p->set((float) params.getProperty(juce::Identifier(p->id), p->def));
                             const auto maps = json.getProperty("maps", {});
                             for (auto* m : tune.maps)
                             {
                                 const auto rowsVar = maps.getProperty(juce::Identifier(m->id), {});
                                 if (!rowsVar.isArray() || rowsVar.size() != m->ny()) continue;
                                 for (int iy = 0; iy < m->ny(); ++iy)
                                 {
                                     const auto row = rowsVar[iy];
                                     if (!row.isArray() || row.size() != m->nx()) continue;
                                     for (int ix = 0; ix < m->nx(); ++ix) m->set(ix, iy, (float) row[ix]);
                                 }
                             }
                             refreshAllPages();
                         });
}

void MainComponent::refreshAllPages()
{
    paramsPage->refresh();
    mapsPage->refresh();
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent(deviceManager, 0, 0, 2, 2, false, false, true, false);
    selector->setSize(520, 380);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(selector);
    o.dialogTitle = "Audio settings";
    o.dialogBackgroundColour = colours::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}
