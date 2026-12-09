#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <iostream>

namespace
{

class ConsoleLogger final : public juce::Logger
{
    void logMessage (const juce::String& message) override { std::cout << message << std::endl; }
};

}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    ConsoleLogger logger;
    juce::Logger::setCurrentLogger (&logger);

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);

    if (argc > 1)
        runner.runTestsInCategory (argv[1]);
    else
        runner.runAllTests();

    int failures = 0, passes = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        failures += runner.getResult (i)->failures;
        passes += runner.getResult (i)->passes;
    }
    if (passes + failures == 0)
    {
        std::cout << "NO TESTS RAN" << std::endl;
        juce::Logger::setCurrentLogger (nullptr);
        return 1;
    }

    std::cout << (failures == 0 ? std::string ("ALL TESTS PASSED") : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    juce::Logger::setCurrentLogger (nullptr);
    return failures == 0 ? 0 : 1;
}
