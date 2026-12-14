# Materiais e renderização opcional

[Índice do manual](README.md)

## FXAA opcional

`five_post_mode(FIVE_POST_FXAA)` liga uma passagem leve de antisserrilhamento.
O padrão é `FIVE_POST_DIRECT`, sem alvo extra no caminho LDR. Use
`FIVE_POST_COPY` como controle para comparar composição com e sem filtro.
A configuração deve ser feita em load/update na thread de apresentação;
falha de configuração conserva o modo anterior.

A cena LDR pode usar um alvo de cor RGBA8 com profundidade (cerca de 4 MiB
adicionais em 960 × 544, antes das alocações do driver). No HDR, o FXAA lê
a saída já resolvida pelo tone mapping. A resolução usada pelo filtro é a
da textura fonte. Não há MSAA nem histórico entre quadros; o filtro não
substitui mipmaps.

Deixe o desenho da cena em `FiveApplication.draw` e registre o HUD em
`five_post_overlay(desenhar_hud, contexto)`. O callback roda depois do
pós-processamento, em 960 × 544; passar NULL o remove. HUD desenhado dentro
da cena também recebe o filtro.

O exemplo `python -B tools/build.py --benchmark fxaa` alterna Direto à
esquerda, Cópia à direita, FXAA para cima e HDR para baixo. O teste isolado
`tools/test_fxaa_vita3k.py` confere bordas, regiões planas, HUD e troca entre
LDR/HDR. `five_post_stats()` separa quadros filtrados, cópias e falhas;
os tempos são da espera/submissão na CPU, não medições diretas da GPU.

## Primeiro desenho com material

Uma superfície reúne posições, normais e UVs. O material define textura,
tint, emissão e opções de transparência. A transformação model posiciona o
objeto; view_projection representa a câmera.

```c
/* Dentro de load, com a engine inicializada. */
FiveMaterialDesc description = {
    .texture = 0,
    .tint = { .7f, .8f, 1, 1 },
    .double_sided = 1
};
FiveMaterial material = five_material_create(&description);
/* Crie uma malha com five_surface_create e guarde ambos os handles. */
```

Textura zero seleciona branco interno. Inicializar a descrição inteira com
zero sem definir tint produz multiplicação por zero e pode deixar o objeto
invisível. RGB e emissão devem ser finitos/não negativos; alpha_cutoff fica
em 0..1. Descarte de fragmento ocorre quando o alpha da textura multiplicado
pelo tint fica abaixo de alpha_cutoff.

transparent seleciona blending por alpha e desliga escrita de profundidade.
double_sided desliga o descarte de faces. Um objeto transparente no mundo
também precisa ter FiveObject.transparent ativo para a ordenação correta.

O material retém a textura. Destrua o material antes de destruir essa textura;
uma tentativa de destruir textura ainda retida é rejeitada. Alterações de
material exigem criar uma nova descrição/recurso; não há setter de edição
in-place na API pública.

## Malhas na memória de vídeo (CDRAM)

As superfícies estáticas (comuns, compactas, skinning, instâncias e água) são
alocadas num pool único de 32 MiB na CDRAM, a memória ligada à GPU, com um
suballocador por primeiro encaixe que junta espaços livres vizinhos
(`FIVE_CDRAM_POOL_BYTES` muda o tamanho). Se o pool encher ou não puder ser
criado, a malha volta à memória principal, como antes. A telemetria mostra
`mesh_pool_bytes`, `mesh_pool_used`, `mesh_pool_peak` e `mesh_pool_fallbacks`.
O ganho de banda só aparece no Vita físico; no Vita3K o custo ficou dentro da
variação das medições.

## Mipmaps

Texturas RGBA e PNG com lados em potência de dois a partir de 8 px ganham uma
cadeia completa de mipmaps, até 4 px, gerada na criação por média de 2×2
pixels, e filtragem trilinear. Objetos distantes deixam de cintilar e a GPU lê
menos memória por pixel. A cadeia ocupa cerca de 33% a mais; use
`five_texture_memory(w, h)` para orçamentos (cidade, terreno e bundle já
usam). `five_texture_mipmaps(0)` desliga para as texturas criadas depois.
Texturas BC (DDS do bundle) sobem a cadeia a partir do nível escolhido pela
distância da página, enquanto os níveis tiverem pelo menos 16 px
(`five_texture_bc_levels`), com filtragem trilinear. A média dos níveis RGBA
é feita nos valores sRGB armazenados, sem conversão para linear.

## Desenhos pré-computados

Ao enviar uma lista com pelo menos 16 objetos, `five_draw_submit` prepara antes
o trabalho de vértice das superfícies rígidas (malhas comuns e compactas, sem
pose): matrizes MVP, normal e sombra, buffer de uniforms, estado de vértice e
desenho pré-computados da GXM. Esse trabalho é dividido entre a thread de
desenho e as tarefas dos núcleos 1 e 2. Em seguida a thread de desenho, na
ordem da lista, configura fragmento, texturas e estados e chama
`sceGxmDrawPrecomputed`. Skinning, instâncias, água e objetos além do limite
de memória seguem o caminho normal. A preparação usa até metade da arena de
uniforms do quadro (512 KiB por padrão, `FIVE_UNIFORM_BYTES`); `prepared_draws`
em `five_render_features_stats` e na telemetria conta os desenhos feitos assim.

Dentro de uma lista, o estado da GXM que não mudou desde o desenho anterior
(programas, texturas, uniforms de fragmento, cull e profundidade) não é
enviado de novo, e os valores padrão são restaurados uma vez no fim da lista.
No Vita3K, com a câmera parada e 1000 objetos (260 visíveis), isso reduziu o
envio de cerca de 1060 para 570 µs, com imagens idênticas pixel a pixel.

## Programa básico de superfície

Quando o material é opaco, sem recorte, não é água, e o quadro não tem mapa de
sombra válido nem luzes locais, o motor usa `surface_basic_f`: textura, luz
direcional, ambiente, emissão, névoa, gama e saída HDR, sem os trechos de
sombra, luzes locais e reflexo da água. O resultado é o mesmo do programa
completo nesse caso (conferido pixel a pixel no Vita3K com a câmera parada), e
o programa compilado é cerca de 3,4 vezes menor. Ligar sombra ou luzes locais
volta automaticamente ao programa completo. `basic_draws` conta esses
desenhos. O build `--effects` do distrito não usa essa variante.

## Alpha test e remoção de superfícies ocultas

A GPU do Vita (PowerVR) descarta pixels ocultos antes de sombreá-los, mas só
para shaders sem `discard`. Por isso materiais opacos com `alpha_cutoff == 0`
usam automaticamente uma variante do shader de superfície sem alpha test
(`surface_solid_f`), com o mesmo resultado visual. Materiais com
`alpha_cutoff > 0` (folhagem, grades) e transparentes continuam no programa
com `discard`; use recorte só onde ele for necessário. O contador
`solid_draws` de `five_render_features_stats` (e da telemetria) mostra quantos
desenhos usaram a variante. O build de diagnóstico `--effects` do distrito não
a utiliza.

## Superfícies opacas rápidas

Para geometria estática opaca em LDR, `five_opaque_draw` usa um fragment
shader mais barato que o de `five_surface_draw`. Chame `five_opaque_prepare`
uma vez durante load, fora de draw; a chamada é idempotente e os programas são
liberados no shutdown do renderer.

```c
if (!five_opaque_prepare()) { /* use five_surface_draw */ }
/* dentro de draw */
five_opaque_draw(mesh, material, &model, &vp, FIVE_LAMBERT);
```

- `FIVE_FAST`: cor da textura, sem iluminação.
- `FIVE_LAMBERT`: textura com sol e ambiente fixos no shader, independentes de
  `five_lighting_set`.

Os dois estilos ignoram tint, emissão, luzes locais, sombra e névoa; culling
de dupla face e escrita de profundidade seguem o material. Aceitam apenas
superfícies rígidas, com material opaco sem alpha_cutoff e sem cena HDR ativa.
Skinning, água, materiais transparentes, alpha test, HDR, estilo inválido ou
falta de `five_opaque_prepare` não desenham nada e incrementam o contador de
erros de `five_render_features_stats`.

## Câmera e luz principal

```c
FiveMat4 vp = five_multiply(
    five_perspective(1.0472f, 960.f/544.f, .1f, 100.f),
    five_look_at((FiveVec3){0,2,5}, (FiveVec3){0,0,0}, (FiveVec3){0,1,0}));
FiveLighting light = {
    .direction = { .4f, .8f, .5f },
    .ambient = { .2f, .2f, .2f },
    .color = { 1, .9f, .8f }
};
five_lighting_set(&light);
```

A direção aponta da superfície para a fonte de luz e é normalizada no setter.
Normais de modelo usam inversa transposta: escala não uniforme no model é
tratada, mas transformações singulares são rejeitadas no desenho.

As superfícies usam iluminação ambiente/direcional, até quatro luzes locais,
emissão e neblina. Geometria colorida e sprites são caminhos de desenho
distintos e não recebem automaticamente essa iluminação de material.

## Luzes locais

```c
FiveLocalLight lights[2] = {
    { .position={0,2,1}, .color={1,.4f,.1f}, .radius=5, .intensity=2 },
    { .position={3,4,1}, .direction={0,-1,0}, .color={.2f,.4f,1},
      .radius=8, .intensity=3, .cone_cos=.8f }
};
five_local_lights_set(lights, 2);
```

Direção zero cria uma luz pontual; direção não nula cria um spot. cone_cos é
o cosseno do semiângulo externo do cone, de -1 até um valor menor que 1.
Quanto mais perto de 1, mais estreito. O raio é positivo e limita o alcance.
O fator radial é `(1-distância/raio)^2` dentro da esfera; fora dela é zero.

Os dados são copiados. Escolha na aplicação as quatro luzes relevantes para
o desenho/cena; a engine não percorre uma lista ilimitada para escolher as
mais próximas. `five_local_lights_set(NULL,0)` remove as luzes locais. Elas
não geram mapas de sombra próprios.

## Sombras direcionais

```c
/* Em load/update, nunca em draw. World precisa continuar válido. */
FiveShadowConfig shadow = {
    .size=256, .update_hz=15, .max_casters=32, .pcf=1,
    .bias=.002f, .strength=.8f
};
FiveMat4 light_vp = five_multiply(
    five_orthographic(-10,10,-10,10,.1f,50),
    five_look_at((FiveVec3){4,8,4}, (FiveVec3){0,0,0}, (FiveVec3){0,1,0}));
if (five_shadow_configure(&shadow)) five_shadow_scene(&world, &light_vp);
```

| Campo | Significado e valores |
| --- | --- |
| size | 128, 256 ou 512 pixels por lado |
| update_hz | Frequência máxima de atualização, de 1 a 60 |
| max_casters | Limite por atualização, de 1 a 256 |
| pcf | 0 para comparação simples; 1 para filtro 2x2 |
| bias | Deslocamento de profundidade normalizada, de 0 a 0,1 |
| strength | Intensidade da sombra, de 0 a 1 |

A matriz é copiada; o mundo e suas poses são emprestados. A aplicação escolhe
o foco e a projeção da luz. Um volume muito amplo distribui os mesmos texels
por uma área maior, reduzindo detalhes. Há apenas um mapa, sem cascatas e sem
estabilização automática por texel.

Objetos opacos de superfície e skinned podem projetar sombra. Alpha test é
respeitado. Transparentes, água, geometria colorida e objetos no_shadow são
excluídos. Bounds de um personagem precisam cobrir suas poses, não apenas a
pose de referência. A seleção segue a ordem dos objetos até atingir o limite;
não há prioridade automática por importância visual.

A sombra atenua a luz direcional, preservando ambiente e luzes locais. Fora
do mapa, a superfície continua iluminada. Bias pequeno demais pode causar
acne; grande demais pode separar a sombra do objeto. Ajuste com a escala e a
projeção da cena, não apenas com a resolução.

O mapa é RGBA8 com profundidade codificada em RG. shadow_bytes mede apenas
sua cor; depth e memória de driver são adicionais. Há esperas GPU antes da
reescrita e após o pass. Desative com `five_shadow_configure(NULL)`. Antes
de descartar o mundo, desanexe com `five_shadow_scene(NULL,NULL)`.

## Instancing de objetos rígidos

Props repetidos (árvores, postes, caixas, carros parados) podem compartilhar um
draw call. `five_instanced_create` monta uma malha com até
`FIVE_INSTANCE_MAX` (64) cópias da superfície; cada cópia segue uma entrada da
paleta, que recebe a transform de mundo da instância. O desenho usa o programa
de GPU skinning, então não precisa de shader novo.

```c
FiveMesh crate = five_instanced_create(vertices, 24, indices, 36, FIVE_INSTANCE_MAX);
FiveObject o = {.transform = t, .mesh = crate, .material = wood, .bounds = b};
five_world_add(&world, &o); /* quantos objetos forem necessários */
```

No mundo, use a malha instanciada nos objetos como qualquer outra.
`five_draw_submit` junta os opacos visíveis com a mesma malha e material em
lotes de até 64, mesmo que não estejam adjacentes na lista. Transparentes só se
juntam aos vizinhos consecutivos, preservando a ordem de longe para perto.
Fora do mundo, `five_instanced_draw` recebe as transforms como `FiveBone`
(3x4 por linhas).

Limites: cópias × vértices e cópias × índices até 65535; normais usam o 3x3 da
instância, exatas para rotação e escala uniforme. A paleta de cada draw pelo
caminho de skinning fica num buffer de uniforms próprio, do tamanho exato dos
ossos usados (48 bytes cada), mais cerca de 300 bytes de matrizes. Um lote de
64 instâncias usa cerca de 3,3 KiB; uma instância isolada, cerca de 350 bytes.
A arena de 512 KiB por quadro é compartilhada com os demais draws.
Sombras desenham cada instância separadamente, dentro de `max_casters`.

No benchmark de escala no Vita3K, 1000 objetos (259 visíveis) passaram de
259 para 44 draw calls e de cerca de 1930 para 655 µs por quadro. O ganho no
Vita físico ainda precisa ser medido.

## Skinning na GPU

FiveGpuSkinVertex contém superfície, quatro pesos e quatro índices de ossos.
Os pesos são não negativos e somam 1 com tolerância de 0,0001. Todos os
índices precisam ser válidos, mesmo os associados a peso zero. A paleta
declarada tem de 1 a 64 ossos.

Crie a malha uma vez com `five_skin_mesh_create`. Em draw, envie o model,
view_projection e uma paleta final com `five_skin_mesh_draw`. O total de
ossos enviado precisa corresponder ao declarado na criação. Um objeto no
mundo usa esse caminho quando pose é diferente de NULL e bone_count é válido.

O bind mesh fica residente. A cada submissão são enviados uniforms, incluindo
até aproximadamente 3 KiB de paleta, sem deformar/copiar toda a malha pela
CPU. Uma submissão de sombra também usa uniforms; muitas instâncias skinned
podem consumir a arena do frame. O limite de 64 ossos por malha não equivale
a uma promessa de 256 personagens completos por frame.

O aplicativo monta a paleta final, incluindo inverse bind quando necessário.
Normais dos ossos pressupõem transformações rígidas; escala não uniforme ou
shear dentro da paleta exigiria uma paleta de normais separada. Não há grafo
de animação nem importer de rig integrado.

`five_skin_surface` oferece referência/fallback explícito na CPU. Retorna
vértices e normais em buffer do chamador. Não existe troca automática silenciosa
para CPU se um shader falhar. A aplicação escolhe como tratar criação inválida.

## Água

```c
FiveWaterConfig water = {
    .center={0,0,0}, .width=20, .depth=20,
    .columns=24, .rows=24, .wave_count=2,
    .waves={ {1,0,.12f,2,1.5f,0}, {0,1,.04f,.8f,2,1} }
};
/* Load: FiveMesh lake = five_water_create(&water); */
/* Draw: five_water_draw(lake, water_material, &vp, seconds); */
```

O grid é criado uma vez; deslocamento e normais são calculados no vertex
shader. Linhas/colunas vão de 1 a 64 e há até quatro ondas. Aumentar o grid
melhora a amostragem da forma, mas aumenta os vértices residentes e o custo
de execução do shader.

| Campo de FiveWave | Unidade/função |
| --- | --- |
| direction_x, direction_z | Direção horizontal, normalizada pelo sistema |
| amplitude | Altura em unidades do mundo, não negativa |
| wavelength | Comprimento de onda, ao menos 0,01 |
| speed | Velocidade da fase, radianos por segundo |
| phase | Fase inicial, em radianos |

Use material transparente/two-sided quando adequado e desenhe água depois
dos opacos. Ordenar múltiplas superfícies transparentes continua sendo
responsabilidade da aplicação. A água combina iluminação, neblina, aproximação
de reflexão do céu por Fresnel e highlight do sol. Não há refração, reflexão
real da cena, espuma de costa ou solver de fluido.

`five_water_sample` calcula altura e normal com a mesma fórmula na CPU. x/z
estão no mundo; a função também avalia fora do retângulo do patch, portanto
a aplicação deve testar pertencimento. O tempo é finito e limitado a
±100000 segundos. Sessões maiores exigem gerenciamento de fases/rebase para
evitar perda de precisão. Mudança de vento do clima não altera ondas
implicitamente, preservando a consistência das consultas CPU.

## Clima e horário

FiveClimateKey reúne hour, iluminação, fog RGB, densidade da neblina, vento,
chuva, temperatura e bias de exposição. As chaves de uma curva são ordenadas,
únicas e ficam em [0,24). Até 64 chaves podem formar um ciclo diário.

`five_climate_sample(keys,count,hour,&out)` trata passagem pela meia-noite e
horários negativos. A engine não decide a velocidade do relógio do jogo.
`five_climate_apply(&out,eye)` aplica luz, neblina, fundo e bias adicional HDR.

Para trocar entre condições de tempo sem salto, inicialize
FiveClimateTransition.current com uma amostra válida. Chame transition com
o alvo e a duração; depois step a cada update. Uma transição interrompida
parte do estado atual, sem voltar ao estado anterior. Passe current a apply.

Fog RGB fica em 0..1, densidade em 0..10, rain em 0..1 e exposure_bias em
-16..16. São limites de entrada, não presets visualmente recomendados. Wind
e temperature são metadados interpolados para a simulação da aplicação.
Rain não desenha gotas e não muda automaticamente o material do chão.

## HDR e exposição

Comece com `five_hdr_defaults()` e habilite através de configure. NULL
desabilita. O padrão é 480x272 com medição a 15 Hz; a biblioteca não o liga
automaticamente. A cena é renderizada em RGBA16F, reduzida para medição e
tonemapeada antes da apresentação em 960x544.

| Campo de FiveHdrConfig | Uso |
| --- | --- |
| width, height | Resolução interna; até 960x544, ambos positivos |
| meter_hz | Frequência de medição de luminância, de 1 a 60 |
| minimum_ev, maximum_ev | Limites de exposição, mínimo menor que máximo |
| exposure_bias | Deslocamento da exposição calculada |
| adaptation_speed | Velocidade positiva de aproximação ao alvo |
| curve[3] | a,b,c na função alvo a*luminância^b+c+bias |
| dark[7], bright[7] | Coeficientes da curva filmic e ponto branco |
| dark_at, bright_at | Exposições que orientam a mistura das curvas; diferentes entre si |

Os sete coeficientes são A,B,C,D,E,F,W. A curva antes de normalizar por W é:

```text
f(x) = (x*(A*x + C*B) + D*E) / (x*(A*x + B) + D*F) - E/F
saída linear = f(cor * 2^EV) / f(W)
```

Os defaults usam A=0,15; B=0,5; C=0,1; D=0,2; E=0,02; F=0,3; W=11,2.
Alterações arbitrárias podem produzir uma curva instável mesmo com números
finitos; preserve os defaults até ter um motivo e uma validação visual.

A redução usa alvos 256,64,16 e 4 por lado, mais exposição em ping-pong.
`five_hdr_camera_cut` reinicia a adaptação para uma mudança abrupta de câmera.
Não chame configure a cada frame para alterar o clima: configure realoca
alvos; climate_apply modifica o bias sem essa realocação. Falha ao reconfigurar
HDR pode deixá-lo desligado, portanto confira o retorno.

A redução de resolução e a medição menos frequente são controles de custo.
HDR usa alocações persistentes, passes extras e esperas; não é gratuito nem
uma garantia de melhora de FPS.
