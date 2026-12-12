#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "MapEditor.h"
#include "Widgets.h"
#include "audio/EngineSound.h"
#include "core/Simulator.h"

#include <memory>
#include <vector>

class MapsPage;
class ParamsPage;
class MixerPage;
class DynoPage;

class MainComponent : public juce::AudioAppComponent, private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override;
    void releaseResources() override {}

    // Command-line helpers: --autostart (ignition + crank), --tab=N (open a tab).
    void handleCommandLine(const juce::String& cmd);

    void paint(juce::Graphics& g) override;
    void resized() override;

    ds::Tune tune;
    ds::Simulator sim { tune };
    ds::EngineSound sound { sim };

private:
    void timerCallback() override;
    void updateReadouts(const ds::TelemetryFrame& f);
    void saveTune();
    void loadTune();
    void showAudioSettings();
    void refreshAllPages();
    // Swap the engine: switches the ignition off and loads that engine's stock calibration.
    void selectEngine(int index);

    // Top bar
    juce::TextButton ignitionButton { "Ignition" }, startButton { "START (hold)" };
    juce::ComboBox loadBox, listenerBox;
    juce::Slider dynoRpm, masterVol;
    juce::Label loadLabel { {}, "Load" }, dynoLabel { {}, "Dyno rpm" }, listenLabel { {}, "Listen" }, volLabel { {}, "Volume" };
    juce::TextButton clearFaultsButton { "Clear faults" }, audioButton { "Audio..." };
    juce::TextButton loadButton { "Load tune" }, saveButton { "Save tune" }, stockButton { "Reset to stock" };

    // Left column
    juce::ComboBox engineBox;
    juce::Label engineLabel { {}, "Engine" };
    juce::Slider pedal;
    juce::Label pedalLabel { {}, "Pedal\n(Space = floor it)" };
    ui::DialGauge tacho { "Engine speed", "rpm", 0, 5500, 4800, 1000, 0 };
    ui::DialGauge boostGauge { "Boost", "bar", -0.2f, 2.2f, 1.8f, 0.4f, 2 };
    ui::DialGauge railGauge { "Rail pressure", "bar", 0, 2200, 1900, 400, 0 };
    ui::DialGauge turboGauge { "Turbo speed", "krpm", 0, 260, 220, 40, 0 };
    ui::ReadoutPanel readouts;

    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::unique_ptr<MapsPage> mapsPage;
    std::unique_ptr<ParamsPage> paramsPage;
    std::unique_ptr<MixerPage> mixerPage;
    std::unique_ptr<DynoPage> dynoPage;

    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<float> scratch;
    int autoStartTicks = -1;
    float lastRpm = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
