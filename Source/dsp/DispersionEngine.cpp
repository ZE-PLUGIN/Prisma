#include "dsp/DispersionEngine.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace prisma
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kEnvTimeConstants = 6.907755278982137;  // ln(1000): Decay = queda até 0,1%

    double clampD (double v, double lo, double hi) { return std::min (std::max (v, lo), hi); }
}

double DispersionEngine::noteToHz (int noteNumber)
{
    return 440.0 * std::pow (2.0, (noteNumber - 69) / 12.0);
}

void DispersionEngine::allpassCoefficients (double centerHz, double q, double sr, double& a1, double& a2)
{
    const double w0 = 2.0 * kPi * centerHz / sr;
    const double alpha = std::sin (w0) / (2.0 * q);
    const double a0 = 1.0 + alpha;

    a1 = -2.0 * std::cos (w0) / a0;
    a2 = (1.0 - alpha) / a0;
}

double DispersionEngine::stageGroupDelaySamples (double centerHz, double q, double sr, double hz)
{
    // H = (a2 + a1 z^-1 + z^-2) / (1 + a1 z^-1 + a2 z^-2)
    // Atraso de um polinômio P: Re( Σ k p_k e^{-jωk} / Σ p_k e^{-jωk} ); o de H é o do
    // numerador menos o do denominador.
    double a1 = 0.0, a2 = 0.0;
    allpassCoefficients (clampD (centerHz, 1.0, 0.49 * sr), std::max (q, (double) kMinQ), sr, a1, a2);

    const double w = 2.0 * kPi * hz / sr;
    const std::complex<double> e1 = std::polar (1.0, -w), e2 = std::polar (1.0, -2.0 * w);

    auto delay = [&] (double p0, double p1, double p2)
    {
        const auto sum = p0 + p1 * e1 + p2 * e2;
        const auto weighted = p1 * e1 + 2.0 * p2 * e2;
        return (weighted / sum).real();
    };

    return delay (a2, a1, 1.0) - delay (1.0, a1, a2);
}

double DispersionEngine::stagePhaseRadians (double centerHz, double q, double sr, double hz)
{
    // Num allpass, numerador = e^{-j2ω} × conjugado do denominador D, então
    // fase = -2ω - 2·arg D(e^{jω}). arg D não dá a volta (polos dentro do círculo).
    double a1 = 0.0, a2 = 0.0;
    allpassCoefficients (clampD (centerHz, 1.0, 0.49 * sr), std::max (q, (double) kMinQ), sr, a1, a2);

    const double w = 2.0 * kPi * hz / sr;
    const auto d = 1.0 + a1 * std::polar (1.0, -w) + a2 * std::polar (1.0, -2.0 * w);
    return -2.0 * w - 2.0 * std::arg (d);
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
    envLevel = envOffset = 0.0;
    envRising = false;
    appliedHz = appliedQ = appliedCut = -1.0;
    activeStages = 0;
}

void DispersionEngine::noteOn (int noteNumber, const Params& p)
{
    if (noteNumber < 0 || noteNumber > 127)
        return;

    const bool legato = held.any();
    held.set ((size_t) noteNumber);
    note = noteNumber;

    if (p.envOn && p.midiMode && (p.envRetrigger || ! legato))
        envRising = true;            // sobe a partir do nível atual (0 depois de um envelope inteiro)
}

void DispersionEngine::noteOff (int noteNumber)
{
    if (noteNumber >= 0 && noteNumber <= 127)
        held.reset ((size_t) noteNumber);
}

void DispersionEngine::allNotesOff()
{
    held.reset();
}

double DispersionEngine::baseLog2 (const Params& p) const
{
    double hz = p.frequency;

    if (p.midiMode && note >= 0)
        hz = noteToHz (note);

    const double shift = p.octave + (p.semitones + (double) p.fine) / 12.0;
    return std::log2 (clampD (hz, 1.0, 100000.0)) + shift;
}

double DispersionEngine::finalHz (double log2Hz, const Params& p) const
{
    double hz = std::pow (2.0, log2Hz);

    // Opção A: a dispersão age só acima do corte, então o centro não desce dele
    if (p.subMono && p.subMode == SubMode::A)
        hz = std::max (hz, (double) p.subFreq);

    return clampD (hz, 10.0, 0.45 * sampleRate);
}

double DispersionEngine::targetCenterHz (const Params& p) const
{
    return finalHz (baseLog2 (p), p);
}

double DispersionEngine::currentCenterHz() const
{
    return lastCenterHz;
}

void DispersionEngine::updateAllpass (double centerHz, double q)
{
    double a1 = 0.0, a2 = 0.0;
    allpassCoefficients (centerHz, q, sampleRate, a1, a2);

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
    const double targetLog2 = baseLog2 (p);

    if (needsSnap)
    {
        currentLog2 = targetLog2;
        needsSnap = false;
    }

    const bool envActive = p.envOn && p.midiMode;
    if (! envActive)
    {
        envLevel = 0.0;
        envRising = false;
    }

    const double glideSamples = std::max ((double) p.glideMs, kMinSmoothMs) * 0.001 * sampleRate;
    const double envSamples = clampD (p.envDecayMs, 1.0, 5000.0) * 0.001 * sampleRate / kEnvTimeConstants;
    const double attackSamples = clampD (p.envAttackMs, 0.0, 5000.0) * 0.001 * sampleRate;
    const double ceilingLog2 = std::log2 (clampD (p.envCeiling, 20.0, 0.45 * sampleRate));
    const double envRange = clampD (p.envOctaves, 0.0, 12.0);

    const double cut = clampD (p.subFreq, 20.0, 0.45 * sampleRate);
    if (p.subMono && cut != appliedCut)
    {
        updateCrossover (cut);
        appliedCut = cut;
    }

    for (int start = 0; start < numSamples; start += kSubBlock)
    {
        const int end = std::min (start + kSubBlock, numSamples);
        const double length = end - start;

        // Centro caminha em escala logarítmica até o alvo (Glide)
        currentLog2 = targetLog2 + (currentLog2 - targetLog2) * std::exp (-length / glideSamples);
        if (std::abs (currentLog2 - targetLog2) < 1.0e-5)
            currentLog2 = targetLog2;

        // Envelope: sobe (Attack) até envRange oitavas acima, sem passar do Teto, e cai (Decay)
        const bool decaying = ! envRising;

        if (envRising)
        {
            envLevel = attackSamples < 1.0 ? 1.0 : std::min (1.0, envLevel + length / attackSamples);
            if (envLevel >= 1.0)
                envRising = false;   // o Decay começa no próximo trecho
        }

        const double room = clampD (ceilingLog2 - currentLog2, 0.0, envRange);
        envOffset = envLevel * room;

        if (decaying && envLevel > 0.0)
        {
            envLevel *= std::exp (-length / envSamples);
            if (envLevel < 1.0e-4)
                envLevel = 0.0;
        }

        const double centerHz = finalHz (currentLog2 + envOffset, p);
        lastCenterHz = centerHz;

        if (centerHz != appliedHz || q != appliedQ)
        {
            updateAllpass (centerHz, q);
            appliedHz = centerHz;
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
