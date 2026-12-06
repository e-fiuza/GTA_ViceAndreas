# Vice Andreas

Mecânicas do **GTA San Andreas** trazidas para o **GTA Vice City** (PC, versão 1.0), num único plugin ASI compatível com o Mod Loader.

*English: a single ASI plugin for GTA Vice City 1.0 that adds San Andreas gameplay — swimming and climbing with SA's animations, tuning garages with SA wheels/parts and nitro, busier streets, sturdier bikes, knife stealth kills and gangs that react when you aim at them. In-game text is in Brazilian Portuguese. No game files are distributed: the SA-derived extras are generated on the player's PC from their own copy of San Andreas.*

## O que tem

| Recurso | Detalhes |
|---|---|
| Natação | Boiar, nado de peito, crawl, mergulho com barra de fôlego, afogamento, sair do carro que afunda, entrar em veículo pela água, tela azulada debaixo d'água |
| Escalada | Subir em cais e bordas saindo da água (até 3 m) e muros em terra (0,5–2,7 m), com as animações do SA |
| Oficinas de tuning | Washington Beach e Starfish Island, com ícone próprio no radar: motor, freios, pneus, suspensão, blindagem, nitro, pintura, 17 rodas do SA, peças de lataria (aerofólios, capôs, teto do SA + para-choques e saias feitos sob medida para cada carro), vidro fumê, neon, altura, fumaça dos pneus, cor da roda |
| Nitro | Botão de tiro dentro do carro |
| Ruas | Mais pedestres e carros (multiplicadores no ini) |
| Motos | O Tommy só cai em batidas fortes |
| Stealth kill | Agachado, com faca, por trás de um NPC distraído |
| Gangues | Reagem quando você mira nelas; criminosos e gangues andam armados |

Tudo liga/desliga e se ajusta em `ViceAndreas.ini`.

## Instalar (jogadores)

Baixe o `.zip` da página **Releases** e siga o `LEIA-ME.txt` que vem nele. Resumo:

1. Requisitos: Vice City **1.0** (Steam/Rockstar Launcher precisam de downgrader), [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) e Mod Loader.
2. Copie `modloader\ViceAndreas` para a pasta `modloader` do jogo.
3. Opcional — nadar/escalar, peças, rodas do SA e vidro fumê: com o GTA San Andreas instalado e Python 3, rode `modloader\ViceAndreas\ferramentas\gerar_extras.bat`.

**Ligar/desligar pelo Mod Loader:** em `modloader\modloader.ini`, na seção `[Profiles.Default.IgnoreMods]`, uma linha `ViceAndreas` desliga o mod; apague a linha para religar.

Os saves continuam vanilla (`GTAVCsfN.b`); os upgrades das oficinas ficam em `GTAVCsfN.va` ao lado.

## Por que os extras são gerados no PC do jogador

As animações de natação/escalada, as rodas e peças de tuning vêm dos arquivos do San Andreas, e as peças sob medida e o vidro fumê são calculados a partir dos modelos dos carros do Vice City. Esses arquivos são da Rockstar, então este repositório e o pacote não trazem nenhum deles: `gerar_extras.py` lê a cópia do próprio jogador e escreve o resultado só na pasta do mod. Isso também faz as peças encaixarem em qualquer mod de veículos que o jogador use (basta rodar de novo depois de trocar os carros).

Sem os extras o mod carrega normalmente e só desliga o que depende deles (o registro em `ViceAndreas.log` mostra o que ficou ligado).

## Compilar (desenvolvedores)

- Requisitos: Python 3 com `ziglang` (`python -m pip install ziglang`) — o `build.ps1` usa o `zig c++` para gerar um DLL 32-bit.
- `.\build.ps1` compila e instala em `..\modloader\ViceAndreas` (o repositório fica dentro da pasta do jogo). `-NoInstall` só compila.
- `.\release.ps1` monta `build\ViceAndreas-<versão>.zip` e recusa o pacote se algum arquivo derivado do jogo entrar nele.
- Ferramentas em `tools/` (Python, `numpy` + `pillow`): `anim/sa_to_vc.py` (conversor ANP3 → ANPK), `kit/kit.py` (peças e encaixe), `icone.py` (ícone do radar). `vcexe.py`/`va_analyze.py` usam `pefile` e `capstone` para estudar o executável.

### Como funciona

- Plugin C++ sem SDK externo. Cada endereço do `gta-vc.exe` 1.0 é conferido por assinatura na inicialização; se algo não bate, só aquele recurso desliga e o motivo vai para o log.
- Hooks não destrutivos: o mod redireciona instruções `CALL` e encadeia com quem já estava lá, para conviver com SilentPatch, Widescreen Fix, ClassicAxis, GInput, Modern Car Camera, CLEO e afins.
- Arquivos próprios usam extensões `.vadff`, `.vatxd`, `.vaifp` para o Mod Loader não tratá-los como arquivos do jogo.
- `Harness = 1` no ini liga um modo de teste que lê comandos de `ViceAndreas_cmd.txt` (teleporte, spawn, estado da natação etc.). Deixe 0 para jogar.

## Licença

Código sob a licença MIT (veja `LICENSE`). GTA, Vice City e San Andreas são marcas da Take-Two Interactive; este é um projeto de fãs sem ligação com a Rockstar Games.
