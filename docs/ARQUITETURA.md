# Arquitetura e ciclo de vida

[Índice do manual](README.md)

## Separação das responsabilidades

```mermaid
flowchart TD
    App[Aplicação: estado, regras e conteúdo] --> API[API C pública]
    API --> CPU[Matemática e simulação CPU]
    API --> Vita[Backend Vita e recursos GXM]
    Vita --> Stream[Worker de leitura]
    Vita --> Audio[Worker de áudio]
    Vita --> Debug[Worker de telemetria]
    Vita --> GPU[GPU: passes e apresentação]
```

Os headers públicos não expõem tipos do SDK. Isso organiza a fronteira da
plataforma; não significa que já exista um backend para PC ou outro console.
As funções CPU podem ser testadas independentemente do renderizador.

| Diretório | Responsabilidade |
| --- | --- |
| `include/` | Tipos e funções públicas |
| `include/five_project.h` | Projetos, cenas, formatos e referências persistentes |
| `src/five_*.c` | Matemática, animação, mundo, navegação, ambiente e mixer CPU |
| `src/internal/` | Contratos internos e estruturas de apoio |
| `src/vita/` | GPU, materiais, HDR, streaming, áudio, arquivos e debug Vita |
| `shaders/` | Fontes Cg |
| `src/vita/shaders.h` e `shaders.json` | Programas gerados e seus hashes |
| `examples/` | Aplicação de demonstração e conteúdo mínimo próprio |
| `tests/` | Testes ARM e simulações de sincronização |
| `tools/` | Build, importação, validação e limpeza |
| `docs/` | Manual, contratos e evidências descritas |
| `build/` | Intermediários e evidência local; ignorado pelo Git |

Material privado de migração é isolado e não participa da lista de fontes.
Sua existência não torna um recurso disponível na biblioteca pública.

Projetos e cenas são preparados no PC e carregados por arquivos versionados;
veja [Projetos e cenas](PROJETOS-CENAS.md). A hierarquia e os prefabs não exigem
parser JSON nem recursão de autoria no loop do Vita.

## O que acontece em um frame

1. A engine mede o intervalo desde o frame anterior e limita dt a 0,08 s.
2. Lê o controle e calcula held, pressed, released e os eixos normalizados.
3. Chama `update`, onde a aplicação avança sua lógica e promove recursos.
4. Adquire arenas de GPU; espera a conclusão do slot antes de reutilizá-lo.
5. Atualiza a sombra se estiver habilitada e sua frequência permitir.
6. Abre a cena normal ou o alvo HDR e limpa cor/profundidade.
7. Chama `draw`; a aplicação emite os desenhos.
8. Se HDR estiver ativo, mede luminância quando necessário e faz tonemapping.
9. Finaliza a cena, registra a notificação de conclusão e apresenta o frame.
10. Aproximadamente uma vez por segundo, publica estatísticas e telemetria.

O alvo de 30/60 FPS usa sincronização. O benchmark em C aceita fps=0 para dispensar a espera vertical. Não
altera clocks e não garante que uma cena pesada atinja o alvo. O intervalo
limitado evita passos extremos depois de uma pausa, mas não recupera todo o
tempo de simulação perdido: uma aplicação que precisa disso deve controlar
seu acumulador e seus passos fixos explicitamente.

A inatividade recebe um power tick periódico durante o loop ativo. Isso é
diferente de controlar suspensão ou manter rede disponível com o console
em standby.

## Onde cada operação deve acontecer

| Momento | Operações adequadas |
| --- | --- |
| `load` | Criar materiais/malhas, carregar arquivos, iniciar serviços |
| `update` | Simular, atualizar poses, requisitar streaming, promover uploads, mudar opções |
| `draw` | Emitir comandos de desenho usando recursos prontos |
| `unload` | Desanexar referências, encerrar streamers e liberar recursos da aplicação |

Criação e destruição de recursos GPU não devem acontecer dentro de draw.
Destruir uma malha ou textura pode esperar a GPU; fazer isso continuamente
em update também pode produzir engasgos. Reutilizar recursos é preferível.

As APIs públicas de serviços devem ser chamadas pela thread de apresentação.
O worker de streaming só preenche buffers CPU; o worker de áudio consome sua
fila; o worker de debug atende rede e grava arquivo. A API não é uma interface
geral segura para múltiplos produtores concorrentes.

## Quem é dono de cada dado

| Recurso/dado | Propriedade e duração |
| --- | --- |
| `FiveApplication.user` | Da aplicação; válido até five_run terminar |
| `FiveConfig.data_root` | String emprestada; mantenha-a válida durante a execução |
| Vértices/índices de criação de malha | Copiados para o recurso; a origem pode ser liberada após sucesso |
| Pixels de five_texture_rgba e PCM de five_sound_create | Copiados durante a criação |
| Material | Copia sua descrição e retém referência à textura |
| `FiveWorld` | Memória da aplicação; guarda cópias dos objetos |
| Malha/material citados por objeto | Não são possuídos nem destruídos pelo mundo |
| Pose de objeto e mundo das sombras | Ponteiros emprestados; devem continuar válidos |
| Descrições/nomes de células | Emprestados pelo streamer até seu shutdown |
| Dados retornados por five_stream_data | Válidos somente enquanto o blob estiver retido |
| Buffers de partículas, poses, navegação | Fornecidos e gerenciados pela aplicação |

Handles são inteiros opacos com slot e geração. Zero significa inválido.
Não salve handles em arquivos como identificadores permanentes e não faça
aritmética com eles. Depois de destruir/remover um recurso, descarte o handle.
O teste de geração ajuda a rejeitar referências antigas, mas não substitui
a ordem correta de liberação.

## Convenções matemáticas

Posições usam xyz; exemplos de personagem, água e câmera usam Y como altura.
A unidade do mundo é definida pela aplicação e precisa ser consistente com
raios, velocidades, distâncias de luz e comprimentos de onda.

`FiveMat4` usa armazenamento por colunas. A composição normal é
`projection * view * model`, com `five_multiply(a,b)` produzindo a*b.
Translação está nos elementos 12,13,14. Ângulos são em radianos. A perspectiva
e a projeção ortográfica usam profundidade de clip de -1 a 1.

`FiveBone` tem outra disposição: matriz afim 3x4 por linhas. Para uma posição:

```text
x' = m[0]*x + m[1]*y + m[2]*z + m[3]
y' = m[4]*x + m[5]*y + m[6]*z + m[7]
z' = m[8]*x + m[9]*y + m[10]*z + m[11]
```

Não copie uma FiveMat4 diretamente para uma FiveBone. A aplicação prepara a
paleta final de deformação; não há avaliação automática de hierarquia ou
inverse bind a partir de um arquivo de personagem.

## Sincronização da GPU

Há duas arenas transitórias de 2 MiB e duas arenas de uniforms de 512 KiB (`FIVE_UNIFORM_BYTES`),
estas alocadas de forma preguiçosa. O cache só reserva 128 KiB quando solicitado antes de a arena avançar nessa região. O slot só é reutilizado depois da sua notificação de
fragmento. Um caminho serial espera a GPU quando o caminho alternado falha.

Malhas residentes são mapeadas uma vez. A liberação física é adiada até a conclusão do último quadro submetido.
A sombra espera antes de reescrever seu alvo e antes de usá-lo na cena; HDR
mantém esperas entre passes. Essas esperas têm custo, mas removê-las sem
substituir a sincronização pode corromper dados ainda em uso.

Os wrappers do link fazem parte desse contrato. Uniforms e vértices já
submetidos não podem ser sobrescritos apenas porque o callback draw terminou.

## Encerramento

Na aplicação, uma ordem prática é: desanexar o mundo de sombras, encerrar
streamers de células, liberar malhas, destruir materiais e então texturas,
liberar sons e descartar os demais buffers próprios.

O runtime espera trabalho GPU, chama unload e encerra os serviços; depois
destrói recursos remanescentes, arenas e libvita2d. Esse fechamento de
segurança não dispensa a aplicação de liberar referências emprestadas ou
memória que ela própria alocou. Shutdown de áudio/streaming também pode
esperar uma thread finalizar, portanto pertence a uma transição controlada.
