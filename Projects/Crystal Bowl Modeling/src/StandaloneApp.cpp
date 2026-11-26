#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/detail/juce_CreatePluginFilter.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "StandaloneChrome.h"

namespace {
class AudioSettings final : public juce::Component {
public:
    explicit AudioSettings(juce::StandalonePluginHolder& holder)
        : selector(holder.deviceManager, 0, 0, 1, 2, true, false, true, false)
    {
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&selector, false);
        viewport.setScrollBarsShown(true, false);
        for (auto* button : {&save, &load}) addAndMakeVisible(button);
        save.onClick = [&holder] { holder.askUserToSaveState(); };
        load.onClick = [&holder] { holder.askUserToLoadState(); };
    }

    ~AudioSettings() override { viewport.setViewedComponent(nullptr, false); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(findColour(juce::ResizableWindow::backgroundColourId));
        g.setColour(findColour(juce::Label::textColourId));
        g.setFont(juce::FontOptions(18.f));
        g.drawText("AUDIO / MIDI", 20, 12, getWidth() - 40, 31, juce::Justification::centredLeft);
    }

    void resized() override
    {
        viewport.setBounds(20, 50, getWidth() - 40, getHeight() - 106);
        selector.setSize(viewport.getMaximumVisibleWidth() - viewport.getScrollBarThickness(), std::max(520, viewport.getHeight()));
        save.setBounds(20, getHeight() - 38, 120, 27);
        load.setBounds(148, getHeight() - 38, 120, 27);
    }

private:
    juce::AudioDeviceSelectorComponent selector;
    juce::Viewport viewport;
    juce::TextButton save{"Save preset"}, load{"Load preset"};
};

class ResonaWindow final : public juce::ResizableWindow {
public:
    explicit ResonaWindow(juce::PropertySet* properties)
        : ResizableWindow(JucePlugin_Name, juce::Colour(0xff222a31), false), holder(properties, false)
    {
        setUsingNativeTitleBar(false);
        auto editor = std::unique_ptr<juce::AudioProcessorEditor>(holder.processor->createEditorAndMakeActive());
        if (auto* chrome = dynamic_cast<crystal::ui::StandaloneChrome*>(editor.get()))
            chrome->embedStandaloneChrome(std::make_unique<AudioSettings>(holder),
                [this] { setMinimised(true); }, [this] { setFullScreen(!isFullScreen()); },
                [] { juce::JUCEApplicationBase::quit(); }, [this] { return isFullScreen(); });
        setContentOwned(editor.release(), true);
        setResizable(true, false);
        setResizeLimits(640, 410, 2400, 1536);
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto workArea = display != nullptr ? display->userBounds : juce::Rectangle<float>(1000.f, 640.f);
        const auto scale = std::min({1.f, (workArea.getWidth() - 24.f) / 1000.f, (workArea.getHeight() - 24.f) / 640.f});
        addToDesktop(getDesktopWindowStyleFlags());
        centreWithSize(juce::roundToInt(1000 * scale), juce::roundToInt(640 * scale));
        setVisible(true);
    }

    ~ResonaWindow() override
    {
        holder.savePluginState();
        holder.stopPlaying();
        clearContentComponent();
    }

private:
    int getDesktopWindowStyleFlags() const override
    {
        return (ResizableWindow::getDesktopWindowStyleFlags() & ~juce::ComponentPeer::windowHasTitleBar)
            | juce::ComponentPeer::windowHasCloseButton | juce::ComponentPeer::windowHasMinimiseButton;
    }

    juce::StandalonePluginHolder holder;
};

class ResonaApp final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return JucePlugin_Name; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    void initialise(const juce::String&) override
    {
        juce::PropertiesFile::Options options;
        options.applicationName = JucePlugin_Name;
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        properties.setStorageParameters(options);
        window = std::make_unique<ResonaWindow>(properties.getUserSettings());
    }
    void shutdown() override { window.reset(); properties.saveIfNeeded(); }
    void systemRequestedQuit() override { quit(); }

private:
    juce::ApplicationProperties properties;
    std::unique_ptr<ResonaWindow> window;
};
}

juce::JUCEApplicationBase* juce_CreateApplication() { return new ResonaApp; }
