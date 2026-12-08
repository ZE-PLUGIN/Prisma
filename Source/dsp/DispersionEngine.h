#pragma once

// Motor de dispersão de fase do Prisma: C++ puro, sem dependência do JUCE.
//
// Uma cascata de até 15 filtros allpass de 2ª ordem, todos na mesma frequência
// central, atrasa cada frequência de um jeito diferente sem mudar o volume.
//
// Frequência central = base × 2^(oitava + semitons/12 + fine/12) × envelope
//   base: a nota MIDI (modo MIDI, depois da primeira nota) ou o campo Frequency.
//   A nota fica em "sample and hold": vale a última nota tocada até chegar outra;
//   soltar a nota não muda o centro.
//   Envelope (só no modo MIDI): a cada nota o centro sobe até Env oitavas acima,
//   nunca acima do Teto, no tempo do Attack (subida linear em oitavas; 0 = começa
//   lá em cima), e depois cai até a nota com curva exponencial em oitavas.
//   Um redisparo durante o envelope sobe a partir de onde ele está, sem salto.
//   Com o redisparo em legato desligado, uma nota que chega com outra ainda
//   segurada muda o centro (com o Glide), mas não recomeça o envelope.
//
// Sub mono: um crossover Linkwitz-Riley de 4ª ordem separa o grave e o soma em mono.
//   Opção A: o grave passa sem dispersão; só a parte de cima é dispersa, e a
//            frequência central nunca fica abaixo do corte. Medição: perto do corte
//            as duas partes ficam fora de fase e a soma perde de 6 a 43 dB.
//   Opção B: dispersa o sinal inteiro e depois soma o grave em mono. Resposta plana.

#include <array>
#include <bitset>

namespace prisma
{

enum class SubMode { A = 0, B = 1 };

struct Params
{
    bool  midiMode   = true;    // true: segue a nota MIDI; false: usa frequency
    float frequency  = 200.0f;  // Hz; no modo MIDI vale até a primeira nota
    int   octave     = 0;       // -2 a +4, nos dois modos
    int   semitones  = 0;       // -6 a +6, nos dois modos
    float fine       = 0.0f;    // -1 a +1 semitom, nos dois modos
    int   amount     = 4;       // número de estágios allpass, 0 a 15
    float q          = 0.707f;  // 0 a 1,41 (abaixo de kMinQ é tratado como kMinQ)
    float glideMs    = 0.0f;    // tempo para a frequência central chegar à nota nova

    bool  envOn       = false;   // envelope de frequência por nota (só no modo MIDI)
    float envOctaves  = 3.0f;    // 0 a 10 oitavas acima do centro, no início da nota
    float envCeiling  = 20000.0f;// Hz; o envelope nunca começa acima disto
    float envAttackMs = 0.0f;    // 0 a 500 ms da nota até o pico
    float envDecayMs  = 150.0f;  // 5 a 1500 ms do pico até chegar praticamente à nota
    bool  envRetrigger = true;   // true: dispara em toda nota, mesmo em legato

    bool  subMono    = false;   // liga o sub mono
    float subFreq    = 120.0f;  // Hz, corte do sub mono, 40 a 400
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
    // O note off só serve para saber se a próxima nota chega em legato.
    void noteOn (int noteNumber, const Params&);
    void noteOff (int noteNumber);
    void allNotesOff();

    void process (float* const* channels, int numChannels, int numSamples, const Params&);

    // Para a interface e os testes
    int    heldNote() const        { return note; }          // -1 = nenhuma nota ainda
    double currentCenterHz() const;                          // centro aplicado agora
    double targetCenterHz (const Params&) const;             // centro sem glide nem envelope
    double envelopeOctaves() const { return envOffset; }     // deslocamento do envelope agora

    static double noteToHz (int noteNumber);

    // Coeficientes do allpass de 2ª ordem (RBJ) e o atraso de grupo de um estágio,
    // em amostras, numa frequência qualquer. A interface usa para desenhar a curva.
    static void allpassCoefficients (double centerHz, double q, double sampleRate,
                                     double& a1, double& a2);
    static double stageGroupDelaySamples (double centerHz, double q, double sampleRate, double hz);

    // Fase de um estágio em radianos, contínua (sem dar a volta): vai de 0 nos graves
    // a -2π na metade da taxa de amostragem, passando por -π no centro.
    // N estágios = N × isso; dobrada em ±180° vira a "serra", com um dente por estágio.
    static double stagePhaseRadians (double centerHz, double q, double sampleRate, double hz);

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
    double baseLog2 (const Params&) const;     // log2 do centro antes do envelope e do sub
    double finalHz (double log2Hz, const Params&) const;

    double sampleRate = 48000.0;
    int channels = 2;
    int note = -1;
    std::bitset<128> held;

    double currentLog2 = 0.0;      // log2 do centro com glide, sem envelope
    bool   needsSnap = true;       // primeira chamada: centro vai direto ao alvo
    double envLevel = 0.0;         // 0 a 1: fração das oitavas do envelope
    bool   envRising = false;      // true durante o Attack
    double envOffset = 0.0;        // oitavas que o envelope soma agora
    double appliedHz = -1.0, appliedQ = -1.0, appliedCut = -1.0;
    double lastCenterHz = 200.0;
    int    activeStages = 0;

    std::array<Biquad, kMaxStages> stages;
    Biquad lp1, lp2, hp1, hp2;     // crossover LR4
};

} // namespace prisma
