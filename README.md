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
| Frequência | 20 Hz a 20 kHz (200 Hz) | Base no modo áudio; no modo MIDI, vale até chegar a primeira nota |
| Oitava | -2 a +4 (0) | Desloca o centro em oitavas, nos dois modos |
| Semitons | -6 a +6 (0) | Slider abaixo da Oitava; desloca em semitons, nos dois modos |
| Fine | -1 a +1 semitom (0) | Ajuste fino (±100 cents), nos dois modos |
| Amount | 0 a 15 estágios (4) | Quantos filtros allpass. 0 = sem efeito. Para graves, 2 a 8 |
| Q | 0 a 1,41 (0,707) | Concentra o atraso perto do centro. Abaixo de 0,05 é tratado como 0,05 |
| Glide | 0 a 500 ms (0) | Tempo para o centro ir de uma nota à outra (sempre há 2 ms contra estalos) |
| Envelope | ligado / desligado (desligado) | Só no modo MIDI: a cada nota o centro começa acima e cai até a nota |
| Env | 0 a 10 oitavas (3) | Quantas oitavas acima o envelope começa |
| Teto | 200 Hz a 20 kHz (20 kHz) | O envelope nunca começa acima disto |
| Attack | 0 a 500 ms (0) | Tempo para o centro subir da nota até o pico (linear em oitavas). 0 = começa no pico |
| Decay | 5 a 1500 ms (150 ms) | Tempo do pico até o centro chegar à nota (queda exponencial em oitavas) |
| Legato | redispara / segue (redispara) | Segue: nota emendada em outra muda o centro (com Glide) sem recomeçar o envelope |
| Sub mono | ligado / desligado (desligado) | Soma em mono o grave abaixo do corte |
| Corte | 40 a 400 Hz (120 Hz) | Corte do sub mono (crossover Linkwitz-Riley 24 dB/oit) |
| Opção | A / B (A) | A: só a parte de cima é dispersa. B: dispersa tudo e depois soma o grave em mono |

Centro = base × 2^(Oitava + Semitons/12 + Fine/12), mais o envelope. A base é a nota MIDI ou a Frequência.

O gráfico no topo mostra, por frequência, o atraso em ms (área) e a fase (linha em serra, dobrada
entre 0° no topo e -360° na base). Cada estágio soma uma volta de fase, então o número de dentes é
o Amount; com Q alto os dentes se apertam perto do centro. Tudo é calculado pela fórmula dos
filtros (os testes conferem com o áudio), com o centro atual marcado e a faixa do sub mono sombreada.

### MIDI
- MIDI mono: vale a **última nota tocada**. Soltar a nota não muda o centro (sample and hold).
- O note off só é lido para saber se a próxima nota chega em legato (envelope).
- Com mais de uma nota ao mesmo tempo, troque a Fonte para Áudio.
- A nota entra na amostra exata em que chega, dentro do bloco.
- Pitch bend e transposição do instrumento não são lidos.

### Projetos salvos com a versão anterior
Os nomes internos dos parâmetros não mudaram, então projetos antigos abrem com os ajustes.
Projetos salvos no **modo áudio** com a versão 0.1 têm a Oitava zerada ao abrir, porque na 0.1 ela
não valia nesse modo e, agora, mudaria o som. No modo MIDI a Oitava salva é mantida.

### Opção A ou B (medido nos testes)
Na **opção A**, perto do corte o grave (sem dispersão) e a parte de cima (dispersa) ficam fora de fase,
e a soma perde de 6 a 43 dB numa faixa em volta do corte (ex.: 90 a 160 Hz com corte em 120 Hz),
dependendo do Amount. Travar o centro no corte não resolve. Na **opção B** a resposta fica plana.
A opção A está como padrão porque foi a decisão de teste; compare as duas no Bitwig.
Com o corte alto (300 a 400 Hz), a opção A quase não dispersa o baixo, porque o centro fica travado no corte.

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
Source/PluginEditor.*           interface com gráfico do atraso (janela redimensionável, 75% a 200%)
Tests/EngineTests.cpp           testes automatizados do motor
```

## Limitações conhecidas
- Mudar Amount, Sub mono ou Opção com o áudio tocando pode estalar.
- Com Attack em 0, o disparo do envelope muda o centro de uma vez no início da nota.
- Um redisparo durante o envelope sobe a partir de onde ele está, sem salto.
- Faixas e curvas são escolhas deste projeto; não é uma cópia do Disperser.

## Licenças
O JUCE tem licença dupla: AGPLv3 ou comercial. Leia o `LICENSE.md` do JUCE antes de distribuir.
O clap-juce-extensions é MIT (projeto não oficial). "Disperser" e "Kilohearts" pertencem aos donos.
