#include "ParityScenarios.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <fstream>

namespace
{

class ParityTests final : public juce::UnitTest
{
public:
    ParityTests() : juce::UnitTest ("FAUST parity", "Parity") {}

    void runTest() override
    {
        std::ifstream file (MFX_TEST_DATA "/faust-reference.bin", std::ios::binary);
        beginTest ("The FAUST reference output is present");
        expect (file.good());
        if (! file.good())
            return;

        for (const auto& scenario : mfxtest::parityScenarios())
        {
            beginTest (juce::String ("Matches the FAUST original: ") + scenario.name);
            const auto port = mfxtest::renderScenario (scenario);
            std::vector<float> reference (port.size());
            file.read (reinterpret_cast<char*> (reference.data()), (std::streamsize) (reference.size() * sizeof (float)));
            expect (file.good());

            double error = 0.0;
            double signal = 0.0;
            for (std::size_t i = 0; i < port.size(); ++i)
            {
                const double d = (double) port[i] - reference[i];
                error += d * d;
                signal += (double) reference[i] * reference[i];
            }
            expectGreaterThan (signal, 1.0);
            expectLessThan (10.0 * std::log10 (std::max (error, 1.0e-30) / signal), scenario.maximumErrorDb);
        }

        beginTest ("The reference holds exactly the rendered scenarios");
        expect (file.peek() == std::char_traits<char>::eof());
    }
};

static ParityTests parityTests;

}
