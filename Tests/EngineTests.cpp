// Testes do motor de dispersão (sem JUCE). Retorna 0 se tudo passar.

#include "dsp/DispersionEngine.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <random>
#include <vector>

using prisma::DispersionEngine;
using prisma::Params;

namespace
{
constexpr double kSr = 48000.0;
constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FALHOU", what);
    if (! ok)
        ++failures;
}

struct Stereo
{
    std::vector<float> l, r;
    explicit Stereo (int n) : l ((size_t) n), r ((size_t) n) {}
    float* ptrs[2];
    float* const* data() { ptrs[0] = l.data(); ptrs[1] = r.data(); return ptrs; }
};

// Processa em blocos de 256 amostras, como faria uma DAW
void run (DispersionEngine& e, Stereo& s, const Params& p)
{
    const int n = (int) s.l.size();
    for (int start = 0; start < n; start += 256)
    {
        float* ptrs[2] { s.l.data() + start, s.r.data() + start };
        e.process (ptrs, 2, std::min (256, n - start), p);
    }
}

double rms (const std::vector<float>& v, int from)
{
    double sum = 0.0;
    for (size_t i = (size_t) from; i < v.size(); ++i)
        sum += (double) v[i] * v[i];
    return std::sqrt (sum / (double) (v.size() - (size_t) from));
}

Stereo sine (double hz, int n, double gainR = 1.0)
{
    Stereo s (n);
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) (0.5 * std::sin (2.0 * kPi * hz * i / kSr));
        s.l[(size_t) i] = x;
        s.r[(size_t) i] = (float) (x * gainR);
    }
    return s;
}

// Centro de energia da resposta ao impulso, em amostras
double energyCentroid (const std::vector<float>& v)
{
    double num = 0.0, den = 0.0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        num += (double) i * v[i] * v[i];
        den += (double) v[i] * v[i];
    }
    return num / den;
}

DispersionEngine prepared()
{
    DispersionEngine e;
    e.prepare (kSr, 2);
    return e;
}
} // namespace

int main()
{
    // 1. Amount 0 não altera nada
    {
        auto e = prepared();
        Params p; p.amount = 0;
        auto s = sine (80.0, 4800);
        const auto original = s.l;
        run (e, s, p);
        check (s.l == original, "Amount 0: saída idêntica à entrada");
    }

    // 2. Allpass: volume igual em várias frequências (regime permanente)
    {
        bool ok = true;
        for (double hz : { 40.0, 110.0, 440.0, 3000.0 })
        {
            auto e = prepared();
            Params p; p.midiMode = false; p.frequency = 110.0f; p.amount = 15; p.q = 1.41f;
            auto s = sine (hz, 96000);
            const double before = rms (s.l, 48000);
            run (e, s, p);
            const double after = rms (s.l, 48000);
            if (std::abs (after / before - 1.0) > 0.005)
            {
                ok = false;
                std::printf ("      %.0f Hz: razão %.4f\n", hz, after / before);
            }
        }
        check (ok, "15 estágios, Q 1,41: volume igual (±0,5%) de 40 Hz a 3 kHz");
    }

    // 3. Mais estágios = mais atraso nos graves (há dispersão de verdade)
    {
        double previous = -1.0;
        bool ok = true;
        for (int amount : { 0, 4, 8, 15 })
        {
            auto e = prepared();
            Params p; p.midiMode = false; p.frequency = 100.0f; p.amount = amount;
            Stereo s (24000);
            s.l[0] = s.r[0] = 1.0f;
            run (e, s, p);
            const double c = energyCentroid (s.l);
            if (c <= previous) ok = false;
            previous = c;
        }
        check (ok, "atraso do impulso cresce com o Amount (0 < 4 < 8 < 15)");
    }

    // 4. Modo MIDI antes da primeira nota usa o campo Frequency
    {
        auto e = prepared();
        Params p; p.frequency = 250.0f;
        auto s = sine (100.0, 512);
        run (e, s, p);
        check (e.heldNote() == -1 && std::abs (e.currentCenterHz() - 250.0) < 0.01,
               "MIDI sem nota: centro = Frequency (250 Hz)");
    }

    // 5. Nota + oitava; sample and hold depois de soltar a nota
    {
        auto e = prepared();
        Params p; p.octave = 1;
        e.noteOn (33, p);                          // A1 = 55 Hz
        auto s = sine (55.0, 4800);
        run (e, s, p);
        const bool first = std::abs (e.currentCenterHz() - 110.0) < 0.01;
        // não existe noteOff que mude algo: o valor fica
        run (e, s, p);
        check (first && std::abs (e.currentCenterHz() - 110.0) < 0.01,
               "nota 33 (55 Hz) com +1 oitava: centro 110 Hz e mantido");

        p.octave = -1;
        run (e, s, p);
        check (std::abs (e.currentCenterHz() - 27.5) < 0.01, "mesma nota com -1 oitava: 27,5 Hz");
    }

    // 6. Última nota tocada manda (MIDI mono)
    {
        auto e = prepared();
        Params p; p.octave = 0;
        e.noteOn (40, p); e.noteOn (45, p);
        auto s = sine (55.0, 4800);
        run (e, s, p);
        check (e.heldNote() == 45 && std::abs (e.currentCenterHz() - 110.0) < 0.01,
               "duas notas: vale a última (45 = 110 Hz)");
    }

    // 7. Modo áudio ignora a nota
    {
        auto e = prepared();
        Params p; p.midiMode = false; p.frequency = 300.0f;
        e.noteOn (33, p);
        auto s = sine (55.0, 2400);
        run (e, s, p);
        check (std::abs (e.currentCenterHz() - 300.0) < 0.01, "modo áudio: centro = Frequency, nota ignorada");
    }

    // 8. Sub mono: centro nunca abaixo do corte
    {
        auto e = prepared();
        Params p; p.octave = 1; p.subMono = true; p.subFreq = 120.0f;
        e.noteOn (28, p);                          // E1 = 41,2 Hz -> 82,4 Hz
        auto s = sine (41.2, 4800);
        run (e, s, p);
        check (std::abs (e.currentCenterHz() - 120.0) < 0.01, "sub mono 120 Hz: centro de 82 Hz sobe para 120 Hz");
    }

    // 9. Sub mono soma o grave em mono (L e R opostos se anulam)
    {
        auto e = prepared();
        Params p; p.midiMode = false; p.frequency = 500.0f; p.subMono = true; p.subFreq = 120.0f;
        auto s = sine (40.0, 96000, -1.0);      // 40 Hz com R invertido
        const double before = rms (s.l, 48000);
        run (e, s, p);
        const double after = rms (s.l, 48000);
        check (after < before * 0.06, "sub mono: 40 Hz em fase oposta cai mais de 24 dB");
    }

    // 10. Resposta em frequência do sub mono, A e B, de 30 a 480 Hz
    {
        auto worstDb = [] (prisma::SubMode mode)
        {
            double worst = 0.0;
            for (double hz = 30.0; hz <= 480.0; hz *= 1.06)
            {
                auto e = prepared();
                Params p; p.midiMode = false; p.frequency = 120.0f; p.amount = 5;
                p.subMono = true; p.subMode = mode;
                auto s = sine (hz, 96000);
                const double before = rms (s.l, 48000);
                run (e, s, p);
                worst = std::min (worst, 20.0 * std::log10 (rms (s.l, 48000) / before));
            }
            return worst;
        };

        const double a = worstDb (prisma::SubMode::A), b = worstDb (prisma::SubMode::B);
        std::printf ("      pior queda: A %.1f dB, B %.2f dB\n", a, b);
        check (b > -0.1, "opção B: resposta plana (±0,1 dB) de 30 a 480 Hz");
        check (a < -6.0, "opção A: buraco perto do corte (comportamento conhecido, medido)");
    }

    // 10b. Opção B não trava o centro no corte
    {
        auto e = prepared();
        Params p; p.octave = 1; p.subMono = true; p.subMode = prisma::SubMode::B;
        e.noteOn (28, p);
        auto s = sine (41.2, 4800);
        run (e, s, p);
        check (std::abs (e.currentCenterHz() - 82.407) < 0.01, "opção B: centro segue a nota (82,4 Hz)");
    }

    // 11. Glide: a frequência leva tempo para chegar
    {
        auto e = prepared();
        Params p; p.octave = 0; p.glideMs = 100.0f;
        e.noteOn (45, p);                          // começa em 110 Hz (primeira nota vai direto)
        auto s = sine (55.0, 480);
        run (e, s, p);
        e.noteOn (57, p);                          // 220 Hz
        Stereo shortBlock (480);                // 10 ms
        run (e, shortBlock, p);
        const double mid = e.currentCenterHz();
        Stereo longBlock (48000);               // +1 s
        run (e, longBlock, p);
        check (mid > 112.0 && mid < 200.0 && std::abs (e.currentCenterHz() - 220.0) < 0.01,
               "glide 100 ms: no meio do caminho após 10 ms, chega em 220 Hz");
    }

    // 12. Estresse: parâmetros e notas aleatórios, saída finita e limitada
    {
        auto e = prepared();
        std::mt19937 rng (1234);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        bool ok = true;
        Stereo s (64);

        for (int block = 0; block < 20000 && ok; ++block)
        {
            Params p;
            p.midiMode = u (rng) > 0.5f;
            p.frequency = 20.0f + u (rng) * 19980.0f;
            p.octave = (int) (u (rng) * 7.0f) - 2;
            p.amount = (int) (u (rng) * 16.0f);
            p.q = u (rng) * 1.41f;
            p.glideMs = u (rng) * 500.0f;
            p.subMono = u (rng) > 0.5f;
            p.subFreq = 40.0f + u (rng) * 360.0f;
            p.subMode = u (rng) > 0.5f ? prisma::SubMode::A : prisma::SubMode::B;
            p.semitones = (int) (u (rng) * 13.0f) - 6;
            p.fine = u (rng) * 2.0f - 1.0f;
            p.envOn = u (rng) > 0.3f;
            p.envOctaves = u (rng) * 10.0f;
            p.envCeiling = 200.0f + u (rng) * 19800.0f;
            p.envDecayMs = 5.0f + u (rng) * 1495.0f;
            p.envAttackMs = u (rng) > 0.5f ? 0.0f : u (rng) * 500.0f;
            p.envRetrigger = u (rng) > 0.5f;

            if (u (rng) > 0.9f)
                e.noteOn ((int) (u (rng) * 128.0f), p);
            if (u (rng) > 0.9f)
                e.noteOff ((int) (u (rng) * 128.0f));

            for (size_t i = 0; i < 64; ++i)
            {
                s.l[i] = u (rng) * 2.0f - 1.0f;
                s.r[i] = u (rng) * 2.0f - 1.0f;
            }

            e.process (s.data(), 2, 64, p);

            for (size_t i = 0; i < 64; ++i)
                if (! std::isfinite (s.l[i]) || ! std::isfinite (s.r[i])
                    || std::abs (s.l[i]) > 50.0f || std::abs (s.r[i]) > 50.0f)
                    ok = false;
        }
        check (ok, "estresse com 20 mil blocos aleatórios: saída finita e limitada");
    }

    // 13. Mono (1 canal) funciona
    {
        DispersionEngine e;
        e.prepare (kSr, 1);
        Params p; p.subMono = true;
        std::vector<float> m (4800, 0.25f);
        float* ptr[1] { m.data() };
        e.process (ptr, 1, 4800, p);
        bool ok = true;
        for (float v : m) if (! std::isfinite (v)) ok = false;
        check (ok, "um canal só, com sub mono: saída finita");
    }

    // 14. Semitons e Fine no modo MIDI
    {
        auto e = prepared();
        Params p; p.semitones = 7;
        e.noteOn (45, p);                       // 110 Hz
        auto s = sine (110.0, 4800);
        run (e, s, p);
        const bool fifth = std::abs (e.currentCenterHz() - 110.0 * std::pow (2.0, 7.0 / 12.0)) < 0.01;
        p.semitones = -6; p.fine = 1.0f;
        run (e, s, p);
        check (fifth && std::abs (e.currentCenterHz() - 110.0 * std::pow (2.0, -5.0 / 12.0)) < 0.01,
               "MIDI: +7 semitons = 164,8 Hz; -6 st + fine +1 = 82,4 Hz");
    }

    // 15. Oitava, Semitons e Fine também deslocam a Frequência no modo áudio
    {
        auto e = prepared();
        Params p; p.midiMode = false; p.frequency = 200.0f; p.octave = 1; p.semitones = 3; p.fine = -0.5f;
        auto s = sine (100.0, 480);
        run (e, s, p);
        check (std::abs (e.currentCenterHz() - 200.0 * std::pow (2.0, 1.0 + 2.5 / 12.0)) < 0.01,
               "modo áudio: 200 Hz +1 oit +3 st -0,5 fine = 461,9 Hz");
    }

    // 16. Envelope: começa Env oitavas acima e chega à nota no tempo do Decay
    {
        auto e = prepared();
        Params p; p.envOn = true; p.envOctaves = 3.0f; p.envDecayMs = 150.0f;
        e.noteOn (45, p);                       // 110 Hz -> começa em 880 Hz
        Stereo first (16);
        run (e, first, p);
        const double start = e.currentCenterHz();
        Stereo half (3600);                     // +75 ms
        run (e, half, p);
        const double middle = e.currentCenterHz();
        Stereo rest (3600);                     // 150 ms no total
        run (e, rest, p);
        std::printf ("      início %.0f Hz, 75 ms %.1f Hz, 150 ms %.2f Hz\n", start, middle, e.currentCenterHz());
        check (std::abs (start - 880.0) < 1.0 && middle > 111.0 && middle < 200.0
                   && std::abs (e.currentCenterHz() - 110.0) < 0.5,
               "envelope 3 oit, 150 ms: 880 Hz no disparo, cai rápido e chega a 110 Hz");
    }

    // 17. Teto: o envelope não começa acima dele
    {
        auto e = prepared();
        Params p; p.envOn = true; p.envOctaves = 10.0f; p.envCeiling = 2000.0f;
        e.noteOn (45, p);
        Stereo first (16);
        run (e, first, p);
        const bool capped = std::abs (e.currentCenterHz() - 2000.0) < 1.0;

        auto e2 = prepared();
        Params p2 = p; p2.envCeiling = 200.0f;
        e2.noteOn (69, p2);                     // 440 Hz, já acima do teto
        Stereo first2 (16);
        run (e2, first2, p2);
        check (capped && std::abs (e2.currentCenterHz() - 440.0) < 0.01,
               "teto 2 kHz: começa em 2 kHz; nota acima do teto: sem envelope");
    }

    // 18. Envelope desligado e modo áudio não disparam
    {
        auto e = prepared();
        Params p; p.envOctaves = 5.0f;          // envOn = false (padrão)
        e.noteOn (45, p);
        Stereo s1 (16);
        run (e, s1, p);
        const bool off = std::abs (e.currentCenterHz() - 110.0) < 0.01;

        auto e2 = prepared();
        Params p2; p2.midiMode = false; p2.envOn = true; p2.frequency = 300.0f;
        e2.noteOn (45, p2);
        Stereo s2 (16);
        run (e2, s2, p2);
        check (off && std::abs (e2.currentCenterHz() - 300.0) < 0.01,
               "envelope desligado ou modo áudio: sem envelope");
    }

    // 19. Redisparo em legato
    {
        auto legatoCenter = [] (bool retrigger)
        {
            auto e = prepared();
            Params p; p.envOn = true; p.envOctaves = 3.0f; p.envDecayMs = 50.0f; p.envRetrigger = retrigger;
            e.noteOn (45, p);
            Stereo wait (14400);                // 300 ms: envelope acabou
            run (e, wait, p);
            e.noteOn (47, p);                   // 45 ainda segurada: legato
            Stereo first (16);
            run (e, first, p);
            return e.currentCenterHz();
        };

        const double off = legatoCenter (false), on = legatoCenter (true);
        std::printf ("      legato: redisparo desligado %.1f Hz, ligado %.1f Hz\n", off, on);
        check (off < 130.0 && on > 400.0,
               "legato: desligado segue a nota sem envelope; ligado redispara");

        auto e = prepared();
        Params p; p.envOn = true; p.envRetrigger = false;
        e.noteOn (45, p); e.noteOff (45);
        Stereo wait (14400);
        run (e, wait, p);
        e.noteOn (47, p);                       // nota anterior solta: dispara
        Stereo first (16);
        run (e, first, p);
        check (e.currentCenterHz() > 400.0, "redisparo desligado: nota separada ainda dispara");
    }

    // 19b. Attack: o centro sobe da nota até o pico e depois cai
    {
        auto e = prepared();
        Params p; p.envOn = true; p.envOctaves = 3.0f; p.envAttackMs = 50.0f; p.envDecayMs = 150.0f;
        e.noteOn (45, p);                       // 110 Hz -> pico em 880 Hz
        Stereo first (16);
        run (e, first, p);
        const double start = e.currentCenterHz();
        Stereo toMiddle (1184);                 // 25 ms no total
        run (e, toMiddle, p);
        const double middle = e.currentCenterHz();
        Stereo toPeak (1200);                   // 50 ms
        run (e, toPeak, p);
        const double peak = e.currentCenterHz();
        Stereo rest (7200);                     // +150 ms de Decay
        run (e, rest, p);
        std::printf ("      attack 50 ms: início %.0f Hz, 25 ms %.0f Hz, 50 ms %.0f Hz, 200 ms %.1f Hz\n",
                     start, middle, peak, e.currentCenterHz());
        check (start < 120.0 && std::abs (middle - 311.0) < 15.0 && std::abs (peak - 880.0) < 5.0
                   && std::abs (e.currentCenterHz() - 110.0) < 0.5,
               "attack 50 ms: sobe de 110 a 880 Hz (311 Hz no meio, linear em oitavas), depois cai a 110 Hz");
    }

    // 19c. Redisparo no meio do Decay sobe a partir de onde está, sem salto para baixo
    {
        auto e = prepared();
        Params p; p.envOn = true; p.envOctaves = 3.0f; p.envAttackMs = 50.0f; p.envDecayMs = 150.0f;
        e.noteOn (45, p);
        Stereo wait (4800);                     // 100 ms: pico passou, caindo
        run (e, wait, p);
        const double before = e.currentCenterHz();
        e.noteOn (45, p);
        Stereo first (16);
        run (e, first, p);
        check (e.currentCenterHz() >= before * 0.99, "redisparo durante o envelope não salta para baixo");
    }

    // 20. Curva do atraso: fórmula bate com a aproximação analógica no centro
    {
        const double samples = DispersionEngine::stageGroupDelaySamples (110.0, 0.707, kSr, 110.0);
        const double expected = 4.0 * 0.707 / (2.0 * kPi * 110.0) * kSr;   // 4Q/ω0
        const double high = DispersionEngine::stageGroupDelaySamples (110.0, 0.707, kSr, 10000.0);
        std::printf ("      110 Hz: %.1f amostras (%.2f ms), esperado %.1f; 10 kHz: %.3f ms\n",
                     samples, samples / kSr * 1000.0, expected, high / kSr * 1000.0);
        check (std::abs (samples / expected - 1.0) < 0.03 && high / kSr * 1000.0 < 0.05,
               "atraso de um estágio em 110 Hz ≈ 4,1 ms; quase zero em 10 kHz");
    }

    // 20b. Fase: -180° no centro e um dente de serra por estágio
    {
        const double atCenter = DispersionEngine::stagePhaseRadians (110.0, 0.707, kSr, 110.0);

        // Na tela a fase é dobrada entre 0° e -360°: cada volta completa (um estágio) é um dente.
        auto teeth = [] (int stages, double q)
        {
            int wraps = 1;   // o primeiro dente começa em 0°
            double previous = 0.0;
            for (int i = 0; i <= 4000; ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, i / 4000.0);
                const double phase = stages * DispersionEngine::stagePhaseRadians (110.0, q, kSr, hz);
                // cada passagem por -360°, -720°, ... começa um dente novo
                if (i > 0 && std::floor (phase / (2.0 * kPi)) < std::floor (previous / (2.0 * kPi)))
                    ++wraps;
                previous = phase;
            }
            return wraps;
        };

        const int t4 = teeth (4, 0.707), t8 = teeth (8, 0.707), t15 = teeth (15, 1.41);
        std::printf ("      fase no centro %.1f°; dentes: 4 estágios %d, 8 estágios %d, 15 estágios %d\n",
                     atCenter * 180.0 / kPi, t4, t8, t15);
        check (std::abs (atCenter + kPi) < 1.0e-6 && t4 == 4 && t8 == 8 && t15 == 15,
               "fase: -180° no centro; um dente por estágio (4, 8, 15)");
    }

    // 20c. A fase calculada bate com a medida no áudio
    {
        auto e = prepared();
        Params p; p.midiMode = false; p.frequency = 110.0f; p.amount = 3;
        const double hz = 200.0;
        auto s = sine (hz, 96000);
        const auto input = s.l;
        run (e, s, p);
        std::complex<double> in {}, out {};
        for (int i = 48000; i < 96000; ++i)
        {
            const auto ref = std::polar (1.0, -2.0 * kPi * hz * i / kSr);
            in += (double) input[(size_t) i] * ref;
            out += (double) s.l[(size_t) i] * ref;
        }
        const double measured = std::arg (out / in);
        double predicted = std::remainder (3.0 * DispersionEngine::stagePhaseRadians (110.0, 0.707, kSr, hz), 2.0 * kPi);
        double diff = std::remainder (measured - predicted, 2.0 * kPi);
        check (std::abs (diff) < 0.01, "fase calculada = fase medida no áudio (3 estágios, 200 Hz)");
    }

    // 21. Curva do atraso confere com o áudio: atraso medido no centro
    {
        // Uma senoide de 110 Hz passa por 8 estágios; o atraso de fase medido deve
        // ser 8 × o atraso de grupo calculado (num allpass, fase/ω no centro = -π/ω0 por estágio,
        // então comparamos o atraso de grupo com a derivada da fase medida em 109 e 111 Hz).
        auto phaseAt = [] (double hz)
        {
            auto e = prepared();
            Params p; p.midiMode = false; p.frequency = 110.0f; p.amount = 8;
            const int n = 96000;
            auto s = sine (hz, n);
            const auto input = s.l;
            run (e, s, p);
            std::complex<double> in {}, out {};
            for (int i = 48000; i < n; ++i)
            {
                const auto ref = std::polar (1.0, -2.0 * kPi * hz * i / kSr);
                in += (double) input[(size_t) i] * ref;
                out += (double) s.l[(size_t) i] * ref;
            }
            return std::arg (out / in);
        };

        double dphi = phaseAt (111.0) - phaseAt (109.0);
        while (dphi > kPi) dphi -= 2.0 * kPi;
        while (dphi < -kPi) dphi += 2.0 * kPi;
        const double measured = -dphi / (2.0 * kPi * 2.0) * kSr;          // amostras
        const double predicted = 8.0 * DispersionEngine::stageGroupDelaySamples (110.0, 0.707, kSr, 110.0);
        std::printf ("      8 estágios em 110 Hz: medido %.0f, calculado %.0f amostras\n", measured, predicted);
        check (std::abs (measured / predicted - 1.0) < 0.05, "curva calculada = atraso medido no áudio (±5%)");
    }

    std::printf ("\n%s (%d falha%s)\n", failures == 0 ? "TUDO OK" : "HÁ FALHAS",
                 failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
