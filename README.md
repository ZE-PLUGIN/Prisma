# Prisma

Dispersor de fase (cascata de filtros allpass) para graves, no estilo do Disperser da Kilohearts,
com a frequência central seguindo a nota MIDI por oitavas. Feito para baixo em psytrance, techno,
dubstep e afins. Formatos: **CLAP** e **VST3** (AU no macOS). C++17 + JUCE 8. Nome provisório.

> Estado: o motor DSP está compilado e testado. A camada JUCE (plugin e interface)
> ainda não foi compilada; o primeiro build pode pedir ajustes.

## Controles
| Controle | Faixa (padrão) | Função |
|---|---|---|
| Fonte | MIDI / Áudio (MIDI) | MIDI: o centro segue a nota. Áudio: o centro vem de Frequência |
| Frequência | 20 Hz a 20 kHz (200 Hz) | Centro no modo áudio; no modo MIDI, vale até chegar a primeira nota |
| Oitava | -2 a +4 (+1) | Oitavas acima ou abaixo da nota. +1 = o dobro da fundamental |
| Amount | 0 a 15 estágios (4) | Quantos filtros allpass. 0 = sem efeito. Para graves, 2 a 8 |
| Q | 0 a 1,41 (0,707) | Concentra o atraso perto do centro. Abaixo de 0,05 é tratado como 0,05 |
| Glide | 0 a 500 ms (0) | Tempo para o centro ir de uma nota à outra (sempre há 2 ms contra estalos) |
| Sub mono | ligado / desligado (desligado) | Soma em mono o grave abaixo do corte |
| Corte | 60 a 200 Hz (120 Hz) | Corte do sub mono (crossover Linkwitz-Riley 24 dB/oit) |
| Opção | A / B (A) | A: só a parte de cima é dispersa. B: dispersa tudo e depois soma o grave em mono |

### MIDI
- MIDI mono: vale a **última nota tocada**. Soltar a nota não muda nada (sample and hold).
- Com mais de uma nota ao mesmo tempo, troque a Fonte para Áudio.
- A nota entra na amostra exata em que chega, dentro do bloco.
- Pitch bend e transposição do instrumento não são lidos.

### Opção A ou B (medido nos testes)
Na **opção A**, perto do corte o grave (sem dispersão) e a parte de cima (dispersa) ficam fora de fase,
e a soma perde de 6 a 43 dB numa faixa em volta do corte (ex.: 90 a 160 Hz com corte em 120 Hz),
dependendo do Amount. Travar o centro no corte não resolve. Na **opção B** a resposta fica plana.
A opção A está como padrão porque foi a decisão de teste; compare as duas no Bitwig.

## Sem instalar compilador
Suba o projeto para um repositório no GitHub. O workflow `.github/workflows/build.yml` compila para
Windows e deixa os binários em *Actions > execução > Artifacts* (`Prisma-Windows`).
Os binários não são assinados.

## Compilar no Windows
Visual Studio (desenvolvimento para desktop com C++), CMake 3.22+ e Git:
```
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Instalar
Binários em `build/Prisma_artefacts/Release/` (pastas `CLAP` e `VST3`).
- CLAP: `C:\Program Files\Common Files\CLAP\`
- VST3: `C:\Program Files\Common Files\VST3\`

No Bitwig, coloque o Prisma depois do instrumento de baixo e confira se ele recebe as notas
da trilha: o texto no topo da janela passa de "Sem nota MIDI ainda" para o nome da nota.

## Só os testes do motor (sem baixar o JUCE)
```
cmake -B build-test -DPRISMA_BUILD_PLUGIN=OFF
cmake --build build-test --config Release
ctest --test-dir build-test -C Release --output-on-failure
```

## Estrutura
```
Source/dsp/DispersionEngine.*   motor de áudio, sem dependências
Source/PluginProcessor.*        parâmetros, MIDI, estado
Source/PluginEditor.*           interface (janela redimensionável, 75% a 200%)
Tests/EngineTests.cpp           testes automatizados do motor
```

## Limitações conhecidas
- Mudar Amount, Sub mono ou Opção com o áudio tocando pode estalar.
- Faixas e curvas são escolhas deste projeto; não é uma cópia do Disperser.

## Licenças
O JUCE tem licença dupla: AGPLv3 ou comercial. Leia o `LICENSE.md` do JUCE antes de distribuir.
O clap-juce-extensions é MIT (projeto não oficial). "Disperser" e "Kilohearts" pertencem aos donos.
