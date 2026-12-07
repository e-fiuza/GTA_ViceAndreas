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
[Extras do San Andreas](#-extras-do-san-andreas) •
[Controles](#-controles) •
[Configuração](#%EF%B8%8F-configuração) •
[Problemas](#-problemas-comuns) •
[Desenvolvimento](#%EF%B8%8F-para-desenvolvedores)

</div>

---

## 📖 Sobre

**Vice Andreas** é um mod para o **GTA Vice City** de PC que traz recursos de jogabilidade do **GTA San Andreas** para Vice City, sem trocar a cara do jogo.

No Vice City original o Tommy morre ao cair na água, não existe oficina de tuning e as ruas são vazias. Com o mod ele nada e mergulha com as animações do San Andreas, sobe em cais e muros, leva o carro para oficinas com peças, rodas, neon e nitro, e encontra uma cidade mais viva.

- **Um arquivo só:** tudo é um plugin `.asi` instalado como uma pasta do Mod Loader. Não substitui arquivos do jogo e não mexe no executável.
- **Liga e desliga:** pelo Mod Loader, ou recurso por recurso no `ViceAndreas.ini`.
- **Seguro para os saves:** o save do jogo continua original; os upgrades das oficinas ficam num arquivo ao lado.
- **Sem arquivos da Rockstar:** o que vem do San Andreas é gerado no seu PC, a partir da sua cópia do jogo ([por quê?](#-extras-do-san-andreas)).

## ✨ Recursos

### 🏊 Natação e mergulho

<img src="docs/img/mergulho.jpg" alt="Mergulho com a barra de fôlego" width="420" align="right">

- Boiar, **nado de peito** e **crawl**, com as animações do San Andreas convertidas para o esqueleto do Tommy.
- **Mergulho** com barra de **fôlego**: quando acaba, a vida começa a cair; zerou, ele se afoga com a animação do próprio jogo.
- A câmera guia o nado debaixo d'água; soltar os controles faz o Tommy boiar de volta à superfície.
- Respingos, ondinhas e uma camada azulada na tela quando a câmera fica submersa.
- **Carro afundando:** como no SA, o Tommy sai e continua nadando.
- **Entrar em veículo pela água:** o botão de entrar põe o Tommy direto no banco do veículo livre mais próximo.

<br clear="right">

### 🧗 Escalada

<img src="docs/img/escalada.jpg" alt="Tommy subindo num muro" width="420" align="right">

- **Saindo da água:** pule de frente para um cais ou borda (até 3 m) e ele se agarra e sobe.
- **Em terra:** pule de frente para muros e obstáculos de 0,5 a 2,7 m — pulo, agarra, puxa e fica de pé em cima.
- A borda é detectada por linhas de visão, com checagem de espaço livre para não atravessar paredes.

<br clear="right">

### 🔧 Oficinas de tuning

| | |
|:---:|:---:|
| <img src="docs/img/oficina.jpg" alt="Menu da oficina" width="400"> | <img src="docs/img/neon_rodas.jpg" alt="Carro com rodas do SA e neon" width="400"> |
| Menu da oficina de Starfish Island | Rodas do SA, neon e carro rebaixado |
| <img src="docs/img/pecas.jpg" alt="Peças geradas em vários carros" width="400"> | <img src="docs/img/radar.jpg" alt="Ícone da oficina no radar" width="400"> |
| Peças feitas sob medida para cada carro | Ícone próprio no radar e no mapa |

Duas oficinas: **Washington Beach** (garagens perto do Ocean View) e **Starfish Island** (garagem da mansão). Entre no marcador com um carro ou moto.

| Categoria | O que tem |
|---|---|
| **Desempenho** | Motor, freios, pneus, suspensão e blindagem (3 níveis cada) e cargas de **nitro** |
| **Carroceria** | Aerofólios, capôs e entrada de ar de teto do SA; para-choques dianteiros/traseiros e saias laterais **gerados para o formato de cada carro** |
| **Rodas e pneus** | 10 rodas do VC + **17 rodas do SA**, cor da roda e fumaça colorida dos pneus |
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
| **GTA San Andreas para PC + Python 3** | ➖ | Só para os [extras](#-extras-do-san-andreas): natação, escalada, peças, rodas do SA e vidro fumê. |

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
         ├─ data\pedstats.dat
         └─ ferramentas\        ← gerador dos extras
   ```
3. *(Opcional, recomendado)* Gere os [extras do San Andreas](#-extras-do-san-andreas).
4. Abra o jogo. O arquivo `modloader\ViceAndreas\ViceAndreas.log` mostra o que foi ligado.

## 🎁 Extras do San Andreas

As animações de nado e escalada, as rodas e peças de tuning do SA, as peças sob medida e o vidro fumê dependem de arquivos da Rockstar (do San Andreas e dos modelos dos carros do Vice City). Para não distribuir nada disso, **o mod gera esses recursos no seu PC, a partir da sua cópia do San Andreas** — e, de quebra, as peças encaixam nos carros que o *seu* jogo usa, inclusive de outros mods de veículos.

1. Instale o **[Python 3](https://www.python.org/downloads/)** marcando *"Add python.exe to PATH"*.
2. Dê dois cliques em `modloader\ViceAndreas\ferramentas\gerar_extras.bat`.
3. Ele procura o San Andreas sozinho; se não achar, cole a pasta do jogo quando ele pedir. Se faltarem as bibliotecas `numpy`/`pillow`, ele pergunta se pode instalar.
4. Leva uns 2 minutos. Os arquivos vão só para `modloader\ViceAndreas`.

> [!TIP]
> Trocou os carros por outro mod de veículos? Rode o `gerar_extras.bat` de novo para as peças encaixarem nos carros novos.

Sem os extras, o resto do mod funciona normalmente: o Tommy se afoga como no Vice City original, a categoria Carroceria fica indisponível e só as rodas do VC aparecem.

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

Mods que trocam carros funcionam; rode o gerador de extras depois de instalá-los.

## 🩺 Problemas comuns

<details>
<summary><b>O mod não faz nada</b></summary>

Abra `modloader\ViceAndreas\ViceAndreas.log`. Se ele não existir, o ASI não foi carregado: confira o Ultimate ASI Loader e se a pasta está em `modloader\ViceAndreas`. Se aparecer *"executavel nao e o GTA VC 1.0 esperado"*, o jogo não está na versão 1.0.
</details>

<details>
<summary><b>O Tommy continua se afogando</b></summary>

Faltam os extras: rode `ferramentas\gerar_extras.bat`. O log mostra `anim: 14/14 animacoes carregadas` quando está tudo certo.
</details>

<details>
<summary><b>A Carroceria diz "Nada disponível" / não aparecem rodas do SA</b></summary>

Também são extras. Se você trocou de mod de carros depois de gerar, rode o gerador de novo.
</details>

<details>
<summary><b>O gerador diz que não achou o San Andreas</b></summary>

Cole o caminho da pasta que contém `models\gta3.img` e `anim\anim.img`. Também dá para passar a pasta direto: `gerar_extras.bat "D:\Jogos\GTA San Andreas"`.
</details>

## 🗺️ Roadmap

- [x] Ruas movimentadas, motos, stealth kill, reações de gangue
- [x] Oficinas de tuning, nitro, peças, rodas do SA, vidro fumê, neon
- [x] Natação, mergulho e escalada
- [ ] Territórios de gangue por bairro e recrutar membros da gangue Vercetti

## 🛠️ Para desenvolvedores

### Compilar

Requisitos: Windows, PowerShell e Python 3 com o pacote `ziglang` (`python -m pip install ziglang`), que traz o compilador `zig c++` usado para gerar o DLL de 32 bits.

```powershell
.\build.ps1             # compila e instala em ..\modloader\ViceAndreas
.\build.ps1 -NoInstall  # só compila (build\ViceAndreas.asi)
.\release.ps1           # monta build\ViceAndreas-<versão>.zip
```

O repositório é pensado para ficar dentro da pasta do jogo (`Grand Theft Auto Vice City\ViceAndreas_src`). O `release.ps1` recusa o pacote se algum arquivo derivado do jogo entrar nele.

### Estrutura

```
src/
  main.cpp       entrada, verificação do executável, hooks principais, densidade
  infra.cpp      log, ini, utilidades de memória
  swim.cpp       natação, mergulho, fôlego, efeitos
  climb.cpp      detecção de bordas e escalada
  anim.cpp       carrega as animações convertidas e toca sem grupo próprio
  tuning.cpp     oficinas, menu, upgrades, nitro, salvamento (.va)
  bodykit.cpp    peças de carroceria e rodas do SA
  looks.cpp      vidro fumê, neon, altura, fumaça, cor da roda
  radar.cpp      ícone das oficinas
  bikes.cpp  stealth.cpp  reactions.cpp  text.cpp  autoload.cpp  harness.cpp
tools/
  gerar_extras.py/.bat   gerador para os jogadores
  anim/sa_to_vc.py       animações ANP3 (SA) → ANPK (VC)
  kit/kit.py             conversão e encaixe das peças, peças geradas, vidro
  icone.py               desenha o ícone do radar
dist/            ini, pedstats, ícone e LEIA-ME que vão no pacote
docs/            especificações e imagens
```

### Como funciona

- **Sem SDK externo.** Cada endereço do `gta-vc.exe` 1.0 que o mod usa é conferido por assinatura de bytes na inicialização. Se algo não bate, só aquele recurso desliga e o motivo vai para o log.
- **Hooks não destrutivos.** O mod redireciona instruções `CALL` e encadeia com o destino anterior, o que permite conviver com outros plugins que mexem nos mesmos lugares.
- **Animações do SA no VC.** O conversor casa os ossos pelo *bone tag*, conjuga os quaternions, corrige as coxas (no VC elas são filhas da coluna, no SA da pélvis) e extrai a translação da raiz para uma curva à parte — o mod move o Tommy por essa curva, presa à borda detectada.
- **Arquivos próprios** usam as extensões `.vadff`, `.vatxd` e `.vaifp` para o Mod Loader não tratá-los como arquivos do jogo.
- **Modo de teste:** `Harness = 1` no ini faz o mod ler comandos de `ViceAndreas_cmd.txt` (teleporte, criar veículos, estado da natação, abrir a oficina etc.) e registrar o resultado no log.

## ⚖️ Créditos e aviso legal

Projeto de fãs, sem ligação com a Rockstar Games ou a Take-Two Interactive. *Grand Theft Auto*, *Vice City* e *San Andreas* são marcas da Take-Two Interactive. Nenhum arquivo dos jogos é distribuído aqui: os recursos derivados deles são gerados na máquina do jogador, a partir das cópias dele.

Agradecimentos às comunidades de modding do GTA, cuja documentação dos formatos RenderWare, IFP e IMG tornou este projeto possível.

## 📄 Licença

Código distribuído sob a [licença MIT](LICENSE).

---

<details>
<summary><b>🇺🇸 English</b></summary>

**Vice Andreas** is a GTA Vice City (PC, v1.0) mod that brings San Andreas gameplay into Vice City as a single ASI plugin installed as a Mod Loader folder:

- swimming and diving with SA's animations, a breath bar and drowning; leaving a sinking car;
- climbing ledges out of the water and walls on land;
- two tuning garages: performance upgrades, nitro, SA wheels, SA spoilers/hoods, bumpers and side skirts generated to fit each car, window tint, neon, ride height, tyre smoke;
- busier streets, sturdier bikes, knife stealth kills, gangs that react when you aim at them.

Requirements: GTA Vice City 1.0, Ultimate ASI Loader, Mod Loader. Install by copying `modloader\ViceAndreas` from the release zip. Toggle it with an `IgnoreMods` entry in `modloader.ini` or `[Geral] Ativado = 0`.

No game files are distributed. The SA-derived extras (animations, SA parts/wheels, generated parts, window tint) are created on the player's PC from their own San Andreas install with `ferramentas\gerar_extras.bat` (needs Python 3). Without them the rest of the mod still works.

In-game text is in Brazilian Portuguese. Code is MIT-licensed.
</details>
