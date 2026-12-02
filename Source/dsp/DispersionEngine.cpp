#include "dsp/DispersionEngine.h"

#include <algorithm>
#include <cmath>

namespace prisma
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    double clampD (double v, double lo, double hi) { return std::min (std::max (v, lo), hi); }
}

double DispersionEngine::noteToHz (int noteNumber)
{
    return 440.0 * std::pow (2.0, (noteNumber - 69) / 12.0);
}

void DispersionEngine::prepare (double newSampleRate, int numChannels)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    reset();
}

void DispersionEngine::reset()
{
    for (auto& s : stages)
        s.clear();

    lp1.clear(); lp2.clear(); hp1.clear(); hp2.clear();
    needsSnap = true;
    appliedLog2 = appliedQ = appliedCut = -1.0;
    activeStages = 0;
}

void DispersionEngine::noteOn (int noteNumber)
{
    if (noteNumber >= 0 && noteNumber <= 127)
        note = noteNumber;
}

double DispersionEngine::targetCenterHz (const Params& p) const
{
    double hz = p.frequency;

    if (p.midiMode && note >= 0)
        hz = noteToHz (note) * std::pow (2.0, p.octave);

    // Opção A: a dispersão age só acima do corte, então o centro não desce dele
    if (p.subMono && p.subMode == SubMode::A)
        hz = std::max (hz, (double) p.subFreq);

    return clampD (hz, 10.0, 0.45 * sampleRate);
}

double DispersionEngine::currentCenterHz() const
{
    return std::pow (2.0, currentLog2);
}

void DispersionEngine::updateAllpass (double centerHz, double q)
{
    // Allpass de 2ª ordem (RBJ). Os coeficientes são os mesmos em todos os estágios.
    const double w0 = 2.0 * kPi * centerHz / sampleRate;
    const double alpha = std::sin (w0) / (2.0 * q);
    const double cosw = std::cos (w0);
    const double a0 = 1.0 + alpha;

    const double a1 = -2.0 * cosw / a0;
    const double a2 = (1.0 - alpha) / a0;

    for (auto& s : stages)
    {
        s.b0 = a2;  s.b1 = a1;  s.b2 = 1.0;
        s.a1 = a1;  s.a2 = a2;
    }
}

void DispersionEngine::updateCrossover (double cutoffHz)
{
    // Linkwitz-Riley de 4ª ordem = dois Butterworth de 2ª ordem em série
    const double w0 = 2.0 * kPi * cutoffHz / sampleRate;
    const double alpha = std::sin (w0) / (2.0 * 0.70710678118654752);
    const double cosw = std::cos (w0);
    const double a0 = 1.0 + alpha;
    const double a1 = -2.0 * cosw / a0;
    const double a2 = (1.0 - alpha) / a0;

    const double lb0 = (1.0 - cosw) * 0.5 / a0, lb1 = (1.0 - cosw) / a0;
    const double hb0 = (1.0 + cosw) * 0.5 / a0, hb1 = -(1.0 + cosw) / a0;

    for (Biquad* f : { &lp1, &lp2 })
    {
        f->b0 = lb0; f->b1 = lb1; f->b2 = lb0; f->a1 = a1; f->a2 = a2;
    }

    for (Biquad* f : { &hp1, &hp2 })
    {
        f->b0 = hb0; f->b1 = hb1; f->b2 = hb0; f->a1 = a1; f->a2 = a2;
    }
}

double DispersionEngine::dispersion (double x, int ch)
{
    for (int i = 0; i < activeStages; ++i)
        x = stages[(size_t) i].run (x, ch);

    return x;
}

void DispersionEngine::process (float* const* data, int numChannels, int numSamples, const Params& p)
{
    if (data == nullptr || numSamples <= 0)
        return;

    const int numCh = std::clamp (numChannels, 0, std::min (channels, kMaxChannels));
    if (numCh == 0)
        return;

    const int wantedStages = std::clamp (p.amount, 0, kMaxStages);

    // Estágios que entram agora começam sem memória do que tocaram antes
    for (int i = activeStages; i < wantedStages; ++i)
        stages[(size_t) i].clear();
    activeStages = wantedStages;

    const double q = clampD (p.q, kMinQ, 1.41);
    const double targetLog2 = std::log2 (targetCenterHz (p));

    if (needsSnap)
    {
        currentLog2 = targetLog2;
        needsSnap = false;
    }

    const double smoothMs = std::max ((double) p.glideMs, kMinSmoothMs);
    const double step = std::exp (-(double) kSubBlock / (smoothMs * 0.001 * sampleRate));

    const double cut = clampD (p.subFreq, 20.0, 0.45 * sampleRate);
    if (p.subMono && cut != appliedCut)
    {
        updateCrossover (cut);
        appliedCut = cut;
    }

    for (int start = 0; start < numSamples; start += kSubBlock)
    {
        const int end = std::min (start + kSubBlock, numSamples);

        // Frequência central caminha em escala logarítmica até o alvo
        currentLog2 = targetLog2 + (currentLog2 - targetLog2) * step;
        if (std::abs (currentLog2 - targetLog2) < 1.0e-5)
            currentLog2 = targetLog2;

        if (currentLog2 != appliedLog2 || q != appliedQ)
        {
            updateAllpass (std::pow (2.0, currentLog2), q);
            appliedLog2 = currentLog2;
            appliedQ = q;
        }

        for (int i = start; i < end; ++i)
        {
            if (! p.subMono)
            {
                for (int ch = 0; ch < numCh; ++ch)
                    data[ch][i] = (float) dispersion (data[ch][i], ch);
                continue;
            }

            const bool optionB = p.subMode == SubMode::B;
            double high[kMaxChannels] {};
            double monoLow = 0.0;

            for (int ch = 0; ch < numCh; ++ch)
            {
                double x = data[ch][i];

                if (optionB)
                    x = dispersion (x, ch);          // B: dispersa antes de separar

                monoLow  += lp2.run (lp1.run (x, ch), ch);
                high[ch]  = hp2.run (hp1.run (x, ch), ch);
            }

            monoLow /= numCh;

            for (int ch = 0; ch < numCh; ++ch)
                data[ch][i] = (float) (monoLow + (optionB ? high[ch] : dispersion (high[ch], ch)));
        }
    }
}

} // namespace prisma
