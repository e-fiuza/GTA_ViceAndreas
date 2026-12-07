<div align="center">

# Vice Andreas

**As mecânicas do GTA San Andreas dentro do GTA Vice City.**

Nadar, mergulhar, escalar, oficinas de tuning, nitro, ruas cheias e gangues que reagem —<br>
tudo num único plugin, que liga e desliga pelo Mod Loader.

[![Versão](https://img.shields.io/github/v/release/e-fiuza/GTA_ViceAndreas?label=vers%C3%A3o&color=ff2e96)](https://github.com/e-fiuza/GTA_ViceAndreas/releases)
![Jogo](https://img.shields.io/badge/GTA%20Vice%20City-1.0%20PC-28e6ff)
![Mod Loader](https://img.shields.io/badge/Mod%20Loader-compat%C3%ADvel-8a2be2)
![Idioma](https://img.shields.io/badge/idioma-PT--BR-009c3b)
[![Licença](https://img.shields.io/badge/licen%C3%A7a-MIT-blue)](LICENSE)

<img src="docs/img/nado.jpg" alt="Tommy nadando em crawl perto da praia" width="820">

[Recursos](#-recursos) •
[Instalação](#-instalação) •
[Controles](#-controles) •
[Configuração](#%EF%B8%8F-configuração) •
[Problemas](#-problemas-comuns) •
[Desenvolvimento](#%EF%B8%8F-para-desenvolvedores)

</div>

---

## 📖 Sobre

**Vice Andreas** é um mod para o **GTA Vice City** de PC que traz recursos de jogabilidade do **GTA San Andreas** para Vice City, sem trocar a cara do jogo.

No Vice City original o Tommy morre ao cair na água, não existe oficina de tuning e as ruas são vazias. Com o mod ele nada e mergulha, sobe em cais e muros, salta obstáculos baixos, leva o carro para oficinas com peças, rodas, neon e nitro, e encontra uma cidade mais viva.

- **Um arquivo só:** tudo é um plugin `.asi` instalado como uma pasta do Mod Loader. Não substitui arquivos do jogo e não mexe no executável.
- **Liga e desliga:** pelo Mod Loader, ou recurso por recurso no `ViceAndreas.ini`.
- **Seguro para os saves:** o save do jogo continua original; os upgrades das oficinas ficam num arquivo ao lado.
- **Copiar e jogar:** animações, rodas e peças são criações do próprio projeto e já vêm no pacote. Não precisa do San Andreas, de Python nem de gerador.
- **Nada da Rockstar no pacote:** nenhum arquivo de jogo é distribuído (o `MANIFESTO.txt` do zip lista a origem de cada arquivo).

## ✨ Recursos

### 🏊 Natação e mergulho

<img src="docs/img/mergulho.jpg" alt="Mergulho com a barra de fôlego" width="420" align="right">

- Boiar (pernada de bicicleta), **nado de peito** com deslize e **crawl** com rolamento do tronco e respiração lateral — animações próprias, feitas para o esqueleto do Tommy.
- O ritmo da braçada acompanha a velocidade do nado.
- **Mergulho** com barra de **fôlego**: quando acaba, a vida começa a cair; zerou, ele se afoga com a animação do próprio jogo.
- A câmera guia o nado debaixo d'água; soltar os controles faz o Tommy boiar de volta à superfície.
- Respingos, ondinhas e uma camada azulada na tela quando a câmera fica submersa.
- **Carro afundando:** o Tommy sai e continua nadando.
- **Entrar em veículo pela água:** o botão de entrar põe o Tommy direto no banco do veículo livre mais próximo.

<br clear="right">

### 🧗 Escalada

<img src="docs/img/escalada.jpg" alt="Tommy subindo num muro" width="420" align="right">

- **Saindo da água:** pule de frente para um cais ou borda (até 3 m) e ele se agarra e sobe.
- **Em terra:** pule de frente para muros de 0,5 a 2,7 m — pulo, agarra, puxa, apoia o pé na borda e fica de pé em cima.
- **Salto de obstáculo:** correndo na direção de um obstáculo baixo (0,5 a 1,2 m, com chão do outro lado), pular faz o Tommy apoiar a mão e passar por cima sem parar.
- A borda é detectada por linhas de visão, com checagem de espaço livre para não atravessar paredes.

<br clear="right">

### 🔧 Oficinas de tuning

| | |
|:---:|:---:|
| <img src="docs/img/oficina.jpg" alt="Menu da oficina" width="400"> | <img src="docs/img/neon_rodas.jpg" alt="Carro com rodas novas e neon" width="400"> |
| Menu da oficina de Starfish Island (Carroceria) | Rodas, neon e carro rebaixado |
| <img src="docs/img/pecas.jpg" alt="Peças geradas em vários carros" width="400"> | <img src="docs/img/radar.jpg" alt="Ícone da oficina no radar" width="400"> |
| Peças feitas sob medida para cada carro | Ícone próprio no radar e no mapa |

Duas oficinas: **Washington Beach** (garagens perto do Ocean View) e **Starfish Island** (garagem da mansão). Entre no marcador com um carro ou moto.

| Categoria | O que tem |
|---|---|
| **Desempenho** | Motor, freios, pneus, suspensão e blindagem (3 níveis cada) e cargas de **nitro** |
| **Carroceria** | 8 aerofólios, 4 capôs com entrada de ar e 2 entradas de teto; para-choques dianteiros/traseiros, lábios, splitters, difusores e saias laterais **gerados no jogo para o formato de cada carro** (inclusive de mods de veículos) |
| **Rodas e pneus** | Rodas do VC + **12 rodas novas** (cinco raios, BBS, deep dish, turbina, off-road...), cor da roda e fumaça colorida dos pneus |
| **Pintura** | Cor principal e secundária |
| **Visual** | **Vidro fumê** (3 níveis), **neon** e altura da suspensão |

Tudo fica salvo junto com o seu save. Os preços podem ser ajustados no ini.

### 🌆 Cidade e combate

<img src="docs/img/gangue.jpg" alt="Gangue partindo para cima depois de ser provocada" width="420" align="right">

- **Ruas mais movimentadas:** mais pedestres e carros (multiplicadores ajustáveis).
- **Gangues reagem:** apontar uma arma para um membro de gangue faz ele e alguns parceiros partirem para cima (fora de missões).
- **Pedestres armados:** criminosos, gangues e alguns valentões de rua andam armados.
- **Stealth kill:** agachado, com faca, por trás de um NPC distraído.
- **Motos:** o Tommy só cai da moto em batidas fortes.
- **Nitro:** botão de tiro dentro do carro.

<br clear="right">

## 📋 Requisitos

| | Obrigatório | Observação |
|---|:---:|---|
| **GTA Vice City para PC, versão 1.0** | ✅ | A versão da Steam/Rockstar Launcher precisa de um *downgrader* para a 1.0. Em outra versão o mod se desliga sozinho e avisa no log. |
| **[Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)** | ✅ | Carrega plugins `.asi`. |
| **Mod Loader** | ✅ | A pasta `modloader` dentro do jogo. |

## 📦 Instalação

1. Baixe o `.zip` da versão mais recente em **[Releases](https://github.com/e-fiuza/GTA_ViceAndreas/releases)**.
2. Copie a pasta `modloader` do zip para a pasta do Vice City, juntando com a sua `modloader` existente:
   ```
   Grand Theft Auto Vice City\
   └─ modloader\
      └─ ViceAndreas\
         ├─ ViceAndreas.asi
         ├─ ViceAndreas.ini
         ├─ icone.vatxd
         ├─ va_anims.vaifp      ← animações
         ├─ va_anims_root.txt
         ├─ pecas\pecas.vadff   ← rodas e peças
         └─ data\pedstats.dat
   ```
3. Abra o jogo. O arquivo `modloader\ViceAndreas\ViceAndreas.log` mostra o que foi ligado.

### Atualizando da 0.5

A instalação ficou mais simples: não precisa mais do GTA San Andreas, do Python nem do `gerar_extras.bat`.

1. Apague a pasta `modloader\ViceAndreas` antiga. Se quiser manter suas configurações, guarde o `ViceAndreas.ini` e copie-o de volta depois.
2. Instale a 0.6 como acima.

> [!NOTE]
> Nos saves, as rodas, aerofólios, capôs e tetos comprados na 0.5 voltam ao original do carro, porque essas peças foram refeitas. O resto do tuning (desempenho, nitro, pintura, para-choques, saias, vidro e visual) continua.

## 🎮 Controles

Os controles seguem os do próprio jogo (teclado ou controle).

| Ação | Como |
|---|---|
| Nadar | Andar |
| Crawl (nado rápido) | Correr, ou **Shift** (configurável) |
| Mergulhar | Pular |
| Subir debaixo d'água | Pular |
| Boiar até a superfície | Soltar os controles |
| Escalar | Pular de frente para a borda ou muro |
| Saltar obstáculo baixo | Pular correndo na direção dele |
| Entrar na oficina | Entrar no marcador com um carro ou moto |
| Menu da oficina | ↑ ↓ escolher, ← → opção, **Enter** comprar, **Backspace** voltar |
| Nitro | Botão de tiro dentro do carro (tecla extra opcional) |
| Stealth kill | Agachado + faca + por trás + botão de tiro |

## ⚙️ Configuração

Tudo fica em `modloader\ViceAndreas\ViceAndreas.ini`, com comentários em português. Cada seção tem seu `Ativado = 1/0`.

| Seção | Principais opções |
|---|---|
| `[Geral]` | `Ativado` — liga/desliga o mod inteiro |
| `[Ruas]` | `DensidadePedestres = 1.6`, `DensidadeCarros = 1.8` (VC original = 0.6; 0 = não mexer) |
| `[Motos]` | `ImpactoParaCair = 175` (VC original = 75) |
| `[StealthKill]` | `Alcance` |
| `[Reacoes]` | `GangueReageAMira`, `TempoMiraMs`, `ParceirosQueAjudam`, chances de pedestres armados |
| `[Tuning]` | `MultiplicadorDePreco` |
| `[Nitro]` | `DuracaoSegundos`, `Forca`, `TeclaExtra` |
| `[Natacao]` | `FolegoSegundos`, `Escalada`, `NeblinaSubaquatica`, `TeclaRapido` |
| `[Debug]` | Modo de teste para desenvolvimento — deixe `0` para jogar |

### Ligar, desligar e desinstalar

- **Desligar pelo Mod Loader:** em `modloader\modloader.ini`, embaixo de `[Profiles.Default.IgnoreMods]`, acrescente uma linha `ViceAndreas`. Para religar, apague a linha.
- **Desligar pelo ini:** `[Geral] Ativado = 0`.
- **Desinstalar:** apague a pasta `modloader\ViceAndreas`.

### Saves

O save do jogo (`GTAVCsfN.b`) continua no formato original. Os upgrades das oficinas ficam em `GTAVCsfN.va`, ao lado. Se você tirar o mod, os saves continuam funcionando — só os upgrades deixam de aparecer.

## 🤝 Compatibilidade

O mod não substitui funções do jogo: ele se encaixa nas chamadas existentes e repassa para quem já estava lá. Foi testado junto com:

SilentPatch · Widescreen Fix · Modern Car Camera · ClassicAxis · GInput · CLEO · 80s Atmosphere Pack · ReShade · Real Traffic Fix

Mods que trocam carros funcionam: as peças sob medida e o vidro fumê são gerados no próprio jogo, para os carros que estiverem instalados.

## 🩺 Problemas comuns

<details>
<summary><b>O mod não faz nada</b></summary>

Abra `modloader\ViceAndreas\ViceAndreas.log`. Se ele não existir, o ASI não foi carregado: confira o Ultimate ASI Loader e se a pasta está em `modloader\ViceAndreas`. Se aparecer *"executavel nao e o GTA VC 1.0 esperado"*, o jogo não está na versão 1.0.
</details>

<details>
<summary><b>O Tommy continua se afogando</b></summary>

Confira se `va_anims.vaifp` e `va_anims_root.txt` estão em `modloader\ViceAndreas`. O log mostra `anim: 13/13 animacoes carregadas` quando está tudo certo.
</details>

<details>
<summary><b>A Carroceria diz "Nada disponível" para um carro</b></summary>

Algumas peças não cabem em todo carro (o encaixe é recusado se a peça atravessaria a lataria). Veículos de serviço e emergência não recebem peças. O log (`pecas:`) diz o que foi gerado para cada modelo.
</details>

## 🗺️ Roadmap

- [x] Ruas movimentadas, motos, stealth kill, reações de gangue
- [x] Oficinas de tuning, nitro, peças, rodas, vidro fumê, neon
- [x] Natação, mergulho e escalada
- [x] Animações, rodas e peças próprias; instalação sem dependências (0.6)
- [ ] Territórios de gangue por bairro e recrutar membros da gangue Vercetti

## 🛠️ Para desenvolvedores

### Compilar

Requisitos: Windows, PowerShell e Python 3 com o pacote `ziglang` (`python -m pip install ziglang`), que traz o compilador `zig c++` usado para gerar o DLL de 32 bits.

```powershell
.\build.ps1             # compila e instala em ..\modloader\ViceAndreas
.\build.ps1 -NoInstall  # só compila (build\ViceAndreas.asi)
.\release.ps1           # monta build\ViceAndreas-<versão>.zip
```

O repositório é pensado para ficar dentro da pasta do jogo (`Grand Theft Auto Vice City\ViceAndreas_src`). O `release.ps1` gera as animações e a biblioteca de peças na hora, grava o `MANIFESTO.txt` com o hash e a origem de cada arquivo e recusa o pacote se entrar qualquer arquivo fora dessa lista.

```powershell
python tools\anim\autor.py --previews     # animações + folhas de prévia em kit_previas\
python tools\kit\biblioteca.py --previews # rodas e peças
python tools\kit\kit.py <carro>           # referência das peças geradas (o oráculo do kitgen.cpp)
```

### Estrutura

```
src/
  main.cpp       entrada, verificação do executável, hooks principais, densidade
  infra.cpp      log, ini, utilidades de memória
  swim.cpp       natação, mergulho, fôlego, efeitos
  climb.cpp      detecção de bordas, escalada e salto de obstáculos
  anim.cpp       carrega as animações e as curvas de raiz, toca sem grupo próprio
  tuning.cpp     oficinas, menu, upgrades, nitro, salvamento (.va)
  bodykit.cpp    catálogo de peças e rodas, encaixe no carro
  kitgen.cpp     gera no jogo as peças sob medida e o vidro fumê de cada carro
  looks.cpp      vidro fumê, neon, altura, fumaça, cor da roda
  radar.cpp      ícone das oficinas
  bikes.cpp  stealth.cpp  reactions.cpp  text.cpp  autoload.cpp  harness.cpp
tools/
  anim/autor.py          animações por poses-chave (nado, escalada, salto)
  anim/autor_previa.py   folhas de prévia das animações
  kit/biblioteca.py      rodas e peças modeladas por código
  kit/kit.py             referência em Python da geração por carro
  kit/compara.py         confere o kitgen.cpp contra o kit.py
  icone.py               desenha o ícone do radar
dist/            ini, pedstats, ícone e LEIA-ME que vão no pacote
docs/            especificações e imagens
```

### Como funciona

- **Sem SDK externo.** Cada endereço do `gta-vc.exe` 1.0 que o mod usa é conferido por assinatura de bytes na inicialização. Se algo não bate, só aquele recurso desliga e o motivo vai para o log.
- **Hooks não destrutivos.** O mod redireciona instruções `CALL` e encadeia com o destino anterior, o que permite conviver com outros plugins que mexem nos mesmos lugares.
- **Animações por poses-chave.** O `autor.py` descreve cada pose em termos do corpo (direção de cada osso, inclinações do tronco), interpola com splines, resolve mãos e pés com cinemática inversa onde eles se apoiam (borda, topo do muro, chão) e grava a translação da raiz numa curva à parte — o mod move o Tommy por essa curva, presa à borda detectada.
- **Peças geradas no jogo.** Na primeira vez que um carro entra na oficina, o `kitgen.cpp` lê a malha do carro carregado e gera para-choques, saias e vidro fumê sob medida (10–40 ms por carro), igual ao `kit.py` dentro de 0,01 mm.
- **Arquivos próprios** usam as extensões `.vadff`, `.vatxd` e `.vaifp` para o Mod Loader não tratá-los como arquivos do jogo.
- **Modo de teste:** `Harness = 1` no ini faz o mod ler comandos de `ViceAndreas_cmd.txt` (teleporte, criar veículos, estado da natação, abrir a oficina etc.) e registrar o resultado no log.

## ⚖️ Créditos e aviso legal

Projeto de fãs, sem ligação com a Rockstar Games ou a Take-Two Interactive. *Grand Theft Auto*, *Vice City* e *San Andreas* são marcas da Take-Two Interactive. Nenhum arquivo dos jogos é distribuído aqui: animações, rodas e peças são criadas pelos scripts do próprio projeto, e o que depende dos carros do jogador é gerado no jogo dele.

Agradecimentos às comunidades de modding do GTA, cuja documentação dos formatos RenderWare, IFP e IMG tornou este projeto possível.

## 📄 Licença

Código distribuído sob a [licença MIT](LICENSE).

---

<details>
<summary><b>🇺🇸 English</b></summary>

**Vice Andreas** is a GTA Vice City (PC, v1.0) mod that brings San Andreas gameplay into Vice City as a single ASI plugin installed as a Mod Loader folder:

- swimming and diving with a breath bar and drowning; leaving a sinking car;
- climbing ledges out of the water and walls on land, vaulting low obstacles;
- two tuning garages: performance upgrades, nitro, 12 new wheels, spoilers and scoops, bumpers and side skirts generated in game to fit each car, window tint, neon, ride height, tyre smoke;
- busier streets, sturdier bikes, knife stealth kills, gangs that react when you aim at them.

Requirements: GTA Vice City 1.0, Ultimate ASI Loader, Mod Loader. Install by copying `modloader\ViceAndreas` from the release zip. Upgrading from 0.5: delete the old `modloader\ViceAndreas` folder first (keep your `ViceAndreas.ini` if you like); San Andreas files and Python are no longer needed. Toggle it with an `IgnoreMods` entry in `modloader.ini` or `[Geral] Ativado = 0`.

No game files are distributed. All animations, wheels and parts are the project's own work (authored by the scripts in `tools/`) and ship ready to use; per-car parts and window tint are generated in game. `MANIFESTO.txt` in the zip lists every file's origin.

In-game text is in Brazilian Portuguese. Code is MIT-licensed.
</details>
