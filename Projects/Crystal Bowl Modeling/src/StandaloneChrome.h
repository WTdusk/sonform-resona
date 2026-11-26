#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace crystal::ui {
struct StandaloneChrome {
    virtual ~StandaloneChrome() = default;
    virtual void embedStandaloneChrome(std::unique_ptr<juce::Component> audioSettings,
        std::function<void()> minimise, std::function<void()> maximise, std::function<void()> close,
        std::function<bool()> isMaximised) = 0;
};
}
