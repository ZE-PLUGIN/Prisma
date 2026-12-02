#pragma once

// Motor de dispersão de fase do Prisma: C++ puro, sem dependência do JUCE.
//
// Uma cascata de até 15 filtros allpass de 2ª ordem, todos na mesma frequência
// central, atrasa cada frequência de um jeito diferente sem mudar o volume.
// A frequência central vem do campo Frequency (modo áudio) ou da nota MIDI,
// deslocada por oitavas (modo MIDI). A nota fica em "sample and hold": vale a
// última nota tocada até chegar outra; soltar a nota não muda nada.
//
// Sub mono: um crossover Linkwitz-Riley de 4ª ordem separa o grave e o soma em mono.
//   Opção A: o grave passa sem dispersão; só a parte de cima é dispersa, e a
//            frequência central nunca fica abaixo do corte. Medição: perto do corte
//            as duas partes ficam fora de fase e a soma perde de 6 a 43 dB.
//   Opção B: dispersa o sinal inteiro e depois soma o grave em mono. Resposta plana.

#include <array>
#include <vector>

namespace prisma
{

enum class SubMode { A = 0, B = 1 };

struct Params
{
    bool  midiMode   = true;    // true: segue a nota MIDI; false: usa frequency
    float frequency  = 200.0f;  // Hz; no modo MIDI vale até a primeira nota
    int   octave     = 1;       // oitavas acima (+) ou abaixo (-) da nota
    int   amount     = 4;       // número de estágios allpass, 0 a 15
    float q          = 0.707f;  // 0 a 1,41 (abaixo de kMinQ é tratado como kMinQ)
    float glideMs    = 0.0f;    // tempo para a frequência central chegar à nota nova
    bool  subMono    = false;   // liga o sub mono
    float subFreq    = 120.0f;  // Hz, corte do sub mono, 60 a 200
    SubMode subMode  = SubMode::A;
};

class DispersionEngine
{
public:
    static constexpr int    kMaxStages   = 15;
    static constexpr int    kMaxChannels = 2;
    static constexpr float  kMinQ        = 0.05f;  // Q = 0 deixaria o filtro instável
    static constexpr double kMinSmoothMs = 2.0;    // suavização mínima, evita estalo
    static constexpr int    kSubBlock    = 16;     // amostras entre recálculos

    void prepare (double sampleRate, int numChannels);
    void reset();

    // MIDI: a última nota tocada vale até a próxima (sample and hold).
    void noteOn (int noteNumber);

    void process (float* const* channels, int numChannels, int numSamples, const Params&);

    // Para a interface e os testes
    int    heldNote() const        { return note; }          // -1 = nenhuma nota ainda
    double currentCenterHz() const;                          // centro aplicado agora
    double targetCenterHz (const Params&) const;             // centro desejado

    static double noteToHz (int noteNumber);

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1[kMaxChannels] {}, z2[kMaxChannels] {};

        double run (double x, int ch)
        {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return y;
        }

        void clear() { for (int c = 0; c < kMaxChannels; ++c) z1[c] = z2[c] = 0.0; }
    };

    void updateAllpass (double centerHz, double q);
    void updateCrossover (double cutoffHz);
    double dispersion (double x, int ch);

    double sampleRate = 48000.0;
    int channels = 2;
    int note = -1;

    double currentLog2 = 0.0;      // log2 do centro aplicado
    bool   needsSnap = true;       // primeira chamada: centro vai direto ao alvo
    double appliedLog2 = -1.0, appliedQ = -1.0, appliedCut = -1.0;
    int    activeStages = 0;

    std::array<Biquad, kMaxStages> stages;
    Biquad lp1, lp2, hp1, hp2;     // crossover LR4
};

} // namespace prisma
