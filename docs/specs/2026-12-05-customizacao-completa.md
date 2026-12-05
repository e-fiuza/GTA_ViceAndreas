# Customização completa de carros — especificação

Data: 2026-12-05. Estado: aprovada em conversa por partes; o usuário pediu para seguir e avaliar tudo junto no final.

## 1. Objetivo

Oficinas do Vice Andreas com customização no estilo GTA 5/6: peças de lataria 3D (aerofólio, parachoques, saias, capô, teto, escapamento, faróis auxiliares), mais rodas, vidro fumê, neon, rebaixamento, cor do aro, fumaça de pneu colorida e acabamento de pintura — **com todas as peças encaixando certinho em todos os carros que o jogo usa**.

O que o usuário disse:
- quer "customização completa assim como no GTA 6": aerofólios, parachoques estilizados, vidro fumê etc.;
- "temos que tomar muito cuidado para todos os modelos se encaixarem certinho";
- pode exportar peças do GTA SA ou modelar peças próprias;
- parachoques: **gerados a partir de cada carro** (escolha dele);
- visuais extras: **todos** (fumê + neon, rebaixar, cor da roda + fumaça, acabamento);
- encaixe: **calculado fora do jogo, com folha de prévias** (escolha dele).

O que é suposição (o usuário pode corrigir):
- "todos os modelos" = os carros que o jogo carrega hoje (80s Atmosphere, que ganha do Xbox Vehicles; Burrito e Pony originais);
- motos: só desempenho, pintura, neon e fumaça;
- carros de serviço/missão (polícia, ambulância, bombeiros, táxi, ônibus, caminhões, carros de missão): sem peças de lataria;
- menos peças bem encaixadas é melhor que muitas tortas: se uma peça não passa no teste de encaixe de um carro, ela não aparece no menu daquele carro.

Sucesso = nenhuma peça flutuando nem atravessando a lataria (conferido por números e por imagem), menu claro, nada quebra save/missões, FPS igual.

## 2. Catálogo

| Categoria | Opções | Origem |
|---|---|---|
| Desempenho | motor, freios, pneus, suspensão, blindagem, nitro (já existem) + pneus à prova de bala | código |
| Aerofólio | original + aerofólios do SA que passarem no encaixe (até ~20). +3% de aderência | SA `spl_*` |
| Parachoque dianteiro | original, lip, splitter, esportivo (lip + aletas) | gerado do parachoque do carro |
| Parachoque traseiro | original, difusor, difusor esportivo (aletas maiores) | gerado do parachoque do carro |
| Saias laterais | nenhuma, lisa, com degrau | gerada da soleira do carro |
| Capô | original + 4 entradas de ar | SA `bnt_b_sc_*` |
| Teto | original + entrada de ar | SA `rf_b_sc_r` |
| Escapamento | original + 5 | SA `exh_b_*` |
| Faróis auxiliares | nenhum, redondos, quadrados | SA `lgt_b_rspt/sspt` |
| Rodas | 10 atuais + 17 do SA; cor do aro; cor da fumaça do pneu | SA `wheel_*` |
| Pintura | cor 1, cor 2, acabamento (normal, metálico, fosco, cromado) | código |
| Vidros e luzes | vidro fumê (3 níveis), neon (8 cores) | código |
| Altura | original, −3, −6, −9 cm | handling |

Peças de lataria saem na cor principal do carro (material de cor primária, como no SA/VC). Lip, splitter e difusor usam material preto fosco ("carbono"). Preços na faixa do SA ($150–$1.000 peças, $500–$1.200 rodas) × `MultiplicadorDePreco`.

Menu em categorias, com submenus; câmera muda por categoria (traseira 3/4, dianteira 3/4, lateral, baixa para neon).

## 3. Ferramenta de encaixe (fora do jogo)

`ViceAndreas_src/tools/kit/` em Python (numpy + Pillow). Roda uma vez e grava o resultado em `modloader/ViceAndreas/pecas/`.

### 3.1 Fontes dos modelos
Resolve o mesmo arquivo que o jogo carrega: `modloader/80s_Atmosphere_Veiculos` (prioridade 80) → outras pastas do modloader respeitando `IgnoreFiles` → `models/gta3.img`. Lista de carros e nomes de TXD vem do `default.ide` ativo.

### 3.2 Leitura
Parser de DFF RW 3.4 (VC) e 3.6 (SA): frames + nomes, atomics, geometria (vértices, triângulos, normais, UV, materiais com cor e nome de textura), extensões. Parser de IMG v1 (VC) e v2 (SA). Parser de TXD D3D8/D3D9 com decodificação DXT1/3/5.

### 3.3 Conversão das peças do SA
- DFF: reescreve versão dos chunks para 3.4 (0x0C02FFFF), remove extensões que o VC não conhece (2dfx, cores noturnas, material de reflexo/especular do SA, breakable, colisão); mantém MatFX.
- Texturas usadas pelas peças vão para um `pecas.txd` D3D8, sem compressão (8888) ou DXT quando já for DXT compatível.
- Tudo num `pecas_sa.dff` (um clump com um atomic por peça, nome = nome da peça).

### 3.4 Pontos de encaixe por carro
Todo cálculo no espaço do carro, usando a malha visível "ok" (chassis_hi, bump_*_hi_ok, boot_hi_ok, bonnet_hi_ok, wings) posicionada pelos frames:
- **Superfícies** por raios verticais numa grade (2 cm): tampa traseira, capô, teto. Ajusta um plano local (altura + inclinação).
- **Aerofólio / capô / teto**: identifica os "pés" da peça (vértices mais baixos agrupados). Escala só na largura (0,8–1,2× do original; fora disso, recusa). Posiciona, inclina com o plano e baixa até cada pé tocar a superfície. Aceita se todos os pés ficam a ≤ 1,5 cm da lataria e nenhum vértice fora dos pés entra > 1 cm na lataria. O aerofólio fica preso no frame do porta-malas (abre junto, some se a tampa cair).
- **Escapamento**: no `exhaust` do carro, apontando para trás; ponta precisa sair atrás do parachoque (raio para trás não bate na lataria). Duplo se o carro tem escape duplo.
- **Faróis auxiliares**: parte frontal baixa do parachoque ou barra no teto (só se o teto passou no teste).
- **Rodas SA**: mesmo sistema de rodas atual (nó da roda + escala da roda do carro).

### 3.5 Peças geradas
- **Lip / splitter / esportivo**: fatia o parachoque dianteiro em x (1 cm); em cada fatia pega o contorno inferior frontal. Lip = tira extrudada para frente/baixo seguindo o contorno (4–6 cm); splitter = placa plana sob o contorno (6–8 cm para frente); esportivo = lip + 2 aletas nos cantos, apoiadas na superfície. Preso ao frame do parachoque.
- **Difusor**: contorno inferior traseiro + 4–6 aletas verticais; preso ao frame do parachoque traseiro.
- **Saias**: entre a borda traseira da caixa de roda dianteira e a dianteira da traseira (das posições/raio das rodas + folga), pega a linha da soleira (x mais externo e z mais baixo da lataria por fatia em y). Extruda um perfil (lisa ou com degrau) 1 cm para fora dela. Presa ao chassis.
- Malhas geradas com normais e UVs, gravadas em `pecas/gerado/<modelo>.dff`.

### 3.6 Testes de encaixe (automáticos)
Para cada carro × peça: folga/penetração máxima em mm, pés apoiados, peça dentro das rodas/portas abertas não conta. Resultado em `encaixe_relatorio.csv`. Só entra no `encaixe.dat` o que passar.

### 3.7 Prévias
Rasterizador próprio (numpy) desenha cada carro com as peças: lateral, traseira 3/4, dianteira 3/4. Gera folhas `previas/<categoria>.png` (grade de carros) e uma por carro. Eu reviso todas; o usuário recebe as folhas.

### 3.8 Saída
- `pecas/pecas_sa.dff`, `pecas/pecas.txd`, `pecas/gerado/*.dff`
- `pecas/encaixe.dat` (texto): por modelo — assinatura da malha (nº de vértices + caixa do chassis_hi), lista de peças disponíveis com frame de destino e matriz 4×3.

## 4. No jogo (ASI)

### 4.1 Módulos
- `bodykit.cpp`: carrega assets (RwStreamOpen 0x6459C0, RwStreamFindChunk 0x64FAC0, RpClumpStreamRead 0x641A10, RwTexDictionaryStreamRead 0x61E710, Get/SetCurrent 0x64E100/0x64E0E0), clona atomics (RpAtomicClone 0x640FD0), prende no frame certo do carro (mesmo esquema das rodas), espelha visibilidade da peça-pai (porta-malas/parachoques caídos), remove ao trocar/carro sumir.
- `carvisuals.cpp`: render callback próprio embrulhando o callback original de cada atomic do carro: antes de desenhar, ajusta cor das peças, vidro fumê (materiais de vidro escurecidos) e acabamento (coeficiente de reflexo MatFX). Depois, restaura. Neon (sombra aditiva colorida sob o carro + luz pontual), altura (limites de suspensão no handling copiado), cor da fumaça de pneu (cor das partículas de fumaça do pneu, se o tipo de partícula aceitar cor; senão a opção não aparece), cor do aro (cor dos materiais da roda).
- `tuning.cpp`: menu vira categorias/submenus + câmeras; save v2.
- Todos os endereços conferidos por assinatura na inicialização; se algo não bate, a função específica é desligada e logada.

### 4.2 Segurança
- Assinatura do modelo diferente do `encaixe.dat` → aquele carro fica sem peças de lataria (log). Pacote de carros trocado = rodar a ferramenta de novo.
- Peças só em carros do jogador/estacionados; nada em carros de missão (createdBy 2) a não ser que já fossem do jogador.
- Save: `.b` continua vanilla; tudo no sidecar `GTAVCsfN.va` versão 2 (lê a versão 1).
- Sem hooks em mira/câmera/pad de outros mods.

## 5. Testes
1. Ferramenta: relatório de encaixe (números) + folhas de prévias revisadas por mim, todos os carros.
2. Jogo via harness: para cada carro do jogo, criar, aplicar todas as peças que passaram, prints em 3 ângulos; abrir/fechar porta-malas; bater até cair parachoque; 20 carros tunados na tela para FPS; salvar/carregar (a pé).
3. Usuário joga e avalia tudo junto.

## 6. Ordem de entrega
1. Ferramenta: leitura, conversão SA, pontos de encaixe, peças do SA + prévias.
2. Jogo: carregar e prender peças do SA, menu por categorias.
3. Peças geradas (lip, splitter, difusor, saias).
4. Visuais (fumê, neon, altura, cor do aro, fumaça, acabamento).
5. Rodas do SA.
Commit ao fim de cada etapa.
