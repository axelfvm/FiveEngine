# Projetos, cenas por arquivos e pipeline de assets

[Índice do manual](README.md)

## O que este sistema resolve

O aplicativo pode abrir um projeto e carregar cenas sem criar no código cada
malha, material, textura ou posição. Os arquivos definem câmera, ambiente,
luzes locais, instâncias, hierarquia, prefabs, colisores e referências de áudio.
O código C fica responsável por comportamento, entrada e decisão de trocar
de cena. Não existe dependência de um conteúdo específico.

Há duas etapas: autoria em JSON/OBJ/PNG/WAV no PC e arquivos compactos no Vita.
O runtime não analisa JSON a cada frame, não recompila OBJ e não pesquisa
diretórios para descobrir assets. Ele consulta tabelas de IDs e referências
geradas pelo pipeline.

## Exemplo completo executável

O projeto de referência está em [examples/file_game](../examples/file_game/project.json).
Ele tem duas condições de cena, cubos instanciados por prefab, piso texturizado,
hierarquia animada e áudio em loop. Uma terceira cena é usada pelo teste de
integridade, sem conteúdo externo.

```powershell
python -B tools/build.py --project examples/file_game/project.json
python -B tools/smoke_vita3k.py --project --exe 'C:/caminho/Vita3K.exe' --firmware 'C:/caminho/perfil-com-firmware'
```

O pacote continua sendo temporário, `build/sandbox.vpk`. A opção --project
seleciona o entry point e os metadados do aplicativo, cozinha o conteúdo em
`build/content/` e empacota somente os arquivos resultantes necessários, além
dos avisos de licença. Sem --project, a demonstração anterior continua sendo
compilada. O exemplo usa o mesmo Title ID no perfil isolado; não instale os
dois como se fossem aplicações distintas sem escolher IDs diferentes.

No exemplo por arquivos: X troca gallery/sunset, círculo cria e cancela uma
carga, quadrado fecha/reabre o projeto, R solicita a cena unread e START sai.
O teste automatizado corrompe apenas a cópia de unread no perfil temporário
para comprovar a rejeição por CRC. O arquivo de autoria não é corrompido.

Para cozinhar sem compilar o executável:

```powershell
python -B tools/cook_project.py examples/file_game/project.json --output build/content
```

O destino precisa ser uma subpasta de build da FiveEngine. Fontes são lidos
dentro da pasta do projeto; caminhos absolutos, traversal e fontes que escapem
por vínculos são rejeitados. Os exemplos são pequenos assets próprios, não
cópias de bancos de outro projeto. A limpeza remove os arquivos cozinhados
de teste e preserva o relatório de dependências.

## Arquivo do projeto

```json
{
  "version": 1,
  "name": "Meu projeto",
  "fps": 60,
  "application": {
    "entry": "main.c",
    "title": "Meu jogo",
    "title_id": "FIVEN0002",
    "version": "00.01"
  },
  "budgets": {
    "stream_bytes": 1048576,
    "mesh_bytes": 16777216,
    "texture_bytes": 16777216,
    "audio_bytes": 4194304
  },
  "assets": {
    "chao": {"type":"mesh", "source":"models/chao.obj"},
    "xadrez": {"type":"texture", "source":"textures/xadrez.png"},
    "som": {"type":"sound", "source":"audio/som.wav"}
  },
  "materials": {
    "piso": {"texture":"xadrez", "tint":[1,1,1,1], "double_sided":true}
  },
  "prefabs": {"objeto":"prefabs/objeto.json"},
  "scenes": {"principal":"scenes/principal.json"},
  "default_scene": "principal"
}
```

Fontes, cenas, prefabs e entry são relativos à pasta do arquivo de projeto.
O entry precisa permanecer nessa pasta ou em descendentes. O builder fornece
FIVE_PROJECT_FPS à compilação da aplicação; o exemplo usa esse valor no
FiveConfig. O runtime não muda clocks nem sobrescreve à força a configuração
de uma aplicação que escolher ignorar a macro.

Campos desconhecidos e chaves JSON duplicadas são rejeitados. Flags precisam
ser booleanos reais; a string "false" não é aceita como false. Números devem
ser finitos, e os campos geométricos comuns têm faixa de autoria limitada para
evitar valores extremos. Use nomes estáveis e únicos no seu projeto.

## Assets e materiais

| Tipo | Fonte | Resultado e dependências |
| --- | --- | --- |
| mesh | OBJ ou F5M1 válido | Superfícies estáticas, bounds calculados e tamanho GPU estimado |
| texture | PNG | Dimensões/CRC de chunks validados; conteúdo referenciado pelo material |
| sound | WAV PCM16, 48 kHz, mono/estéreo | F5A1 com PCM pronto para o mixer |

OBJ com vários usemtl é separado em primitivas. Um asset pode declarar
`"materials":{"Metal":"metal","Glass":"vidro"}` para associar os nomes
do OBJ aos materiais do projeto. Uma instância desse asset vira um grupo
com filhos por primitiva. Um material explícito no nó sobrescreve os bindings
de todas as partes. Os caminhos/IDs gerados aparecem no cook-report.

Os arquivos MTL não são importados automaticamente: as texturas e seus
bindings são declarados no projeto. Também permanecem os limites de polígonos
convexos e capacidade do importador OBJ. Não há importação FBX/glTF, rig ou
clip de animação nesta versão do pipeline. O skinning já existente na engine
continua disponível às aplicações, mas ainda exige preparar seus dados.

Materiais aceitam texture, tint, emission, alpha_cutoff, transparent e
double_sided. Só os materiais usados pela cena e suas dependências são
carregados. Conteúdo idêntico pode usar o mesmo arquivo cozinhado e a mesma
residência GPU, preservando IDs lógicos distintos por meio de aliases.
Malhas, texturas, sons e materiais idênticos são compartilhados entre cenas
simultâneas do mesmo projeto por contagem de referências.

## Arquivo de cena e hierarquia

```json
{
  "camera": {"eye":[0,2,6], "target":[0,0,0], "up":[0,1,0],
             "fov":1.0472, "near":0.1, "far":100},
  "environment": {"hour":12, "direction":[0.4,0.8,0.5],
                  "ambient":[0.2,0.2,0.2], "color":[1,0.9,0.8],
                  "fog":[0.2,0.3,0.4], "fog_density":0.01},
  "lights": [],
  "nodes": [
    {"id":"piso", "mesh":"chao", "material":"piso", "collider":true},
    {"id":"grupo", "position":[2,0,0], "children":[
      {"id":"instancia", "prefab":"objeto", "position":[1,0,0]}
    ]}
  ],
  "audio": [{"asset":"som", "autoplay":true, "loop":false, "gain":0.5, "pan":0}]
}
```

Um nó pode ser um grupo sem malha. A matriz global é parent_global*local.
position/rotation/scale formam T*Rz*Ry*Rx*S; rotation usa radianos. matrix,
quando presente, contém 16 valores column-major e substitui esses campos.
Transformações singulares são rejeitadas. O arquivo cozinhado ordena pais
antes dos filhos, permitindo avaliação linear, sem recursão no Vita.

lod_distance é corte de desenho, não streaming de distância. no_shadow impede
projeção da sombra. Os bounds de render são calculados da malha. Um colisor
true usa os bounds da malha; um objeto também pode definir
`"collider":{"min":[-1,-1,-1],"max":[1,1,1]}`. Grupos sem malha precisam
da forma explícita para ter colisor. No caso de OBJ dividido, true conserva
uma caixa conjunta no grupo da instância.

O runtime transforma colisores em AABBs do mundo quando a hierarquia muda.
Rotações produzem caixas conservadoras; não é colisão exata com triângulos.
`five_scene_colliders` fornece um array emprestado para consultas ou para
`five_character_step`. A cena não move o personagem automaticamente.

### Junção estática por setores

Com `"static_batch": {"sector": 128}` na cena, o cozinhador junta no PC os nós
com `"static": true` que não têm comportamentos (nem eles nem os ancestrais) e
não usam `lod_distance`. As malhas vão para o espaço do mundo, relativas à
origem de cada setor quadrado, com normais pela inversa transposta, e são
agrupadas por setor, material e flag de sombra, divididas a cada 65.535
vértices ou índices. Cada grupo vira um nó `__static/...` com uma malha F5M1
própria. Os nós originais permanecem sem malha, preservando ids, hierarquia e
colisores. As malhas que só serviam a esses nós saem do conjunto residente da
cena. O relatório registra `static_batch` com setores, grupos e nós juntados.
Use para cenário fixo; objetos repetidos e móveis rendem mais com instancing.

## Prefabs e IDs persistentes

Um prefab é um JSON com a descrição de um nó, incluindo filhos. A instância
pode sobrescrever campos do nó raiz; filhos do prefab e da instância são
concatenados. Ciclos e cadeias de prefabs acima de 16 expansões são rejeitados.
A expansão acontece no PC, portanto não cobra parsing recursivo no runtime.

IDs usam CRC32 de nomes com namespace: `asset:nome`, `material:nome`,
`scene:nome` e `node:cena:caminho/do/no`. Use `five_content_id` para obter
o mesmo valor em C. O pipeline verifica colisões de IDs e caminhos de nós
duplicados. Renomear ou reparentear um nó muda seu ID; mudar apenas seu asset
ou transformação não muda esse identificador.

O nome físico dos arquivos usa digest do conteúdo. Assim, uma revisão de asset
pode mudar de arquivo sem alterar seu ID lógico. O cook-report registra IDs,
caminhos, aliases, hashes de fontes/saídas e dependências por cena. Ele permite
inspecionar quais recursos serão necessários e quais budgets são consumidos.

## Carregamento por etapas

Inclua `five_project.h`. Dentro do runtime ativo, abra project.f5p com
five_project_open e crie uma carga com five_scene_begin. ID zero seleciona
a cena padrão. A aplicação pode continuar desenhando a cena anterior.

```c
/* Ilustração: active e pending são mantidos pela aplicação. */
five_scene_update(pending, 1, 262144);
if (five_scene_state(pending) == FIVE_SCENE_READY) {
    FiveScene *old = active;
    if (old) five_scene_deactivate(old);
    if (five_scene_activate(pending)) {
        active = pending;
        pending = NULL;
        if (old) five_scene_unload(old);
    } else {
        five_scene_unload(pending);
        pending = NULL;
        if (old) five_scene_activate(old);
    }
}
```

Update promove até quatro recursos por chamada e respeita upload_bytes.
O orçamento considera o custo residente declarado do asset, não somente o
arquivo comprimido. Se um asset for maior que upload_bytes, ele aguarda:
aumente esse limite ou divida o asset. Não é um orçamento em milissegundos.
O upload de um único recurso não é dividido em pedaços pela API atual.

Leituras e CRC32 são executados no worker. Decode PNG, criação de recursos e
uploads ocorrem na thread principal, fora de draw. Não há malloc recorrente
na atualização de uma cena pronta; descrições e buffers de instância são
alocados na abertura da carga. Hierarquia/colisores são recalculados quando
ficam dirty por five_scene_set_transform.

Uma cena só expõe seu mundo depois de READY. Falha libera recursos parciais,
mantém estado FAILED e um erro consultável; não troca a cena ativa por conta
própria. A aplicação deve chamar unload também para cargas falhadas/canceladas.
Unloading deixa a instância de projeto viva até close. Close recusa projetos
que ainda possuem cenas.

## Propriedade e ativação

O projeto controla as referências de assets e materiais; as cenas compartilham
residência dentro dele. Handles retornados por five_scene_asset/material são
emprestados: não os destrua. Descarregar a última cena que usa um recurso
libera-o respeitando a GPU. Unload também desanexa automaticamente seu mundo
de sombras, se estiver anexado.

Ativar aplica ambiente/luzes e enfileira autoplay uma vez. Desativar para só
as vozes dessa cena e mantém os assets. Ela não restaura o ambiente de outra
cena: ative explicitamente a cena escolhida. A barreira de áudio pode esperar
o worker, sendo indicada para a troca de cena. Não faça activate/deactivate
em um ciclo contínuo de frames. Para usar até 16 vozes no novo cenário, pare
as vozes do anterior antes de iniciar o autoplay novo.

O projeto inicia streaming/áudio quando precisa e quando ainda não existem.
Ao fechar o último projeto, encerra somente os serviços iniciados por ele.
Se a aplicação fornece serviços próprios, deve mantê-los ativos até fechar
as cenas/projetos; o cache fornecido precisa comportar stream_budget. Não
use recursos manuais que dependam de um serviço possuído pelo projeto depois
de fechá-lo.

five_scene_draw usa a câmera do arquivo. Uma aplicação com câmera própria
pode desenhar o mundo diretamente com five_world_draw e aplicar o clima de
five_scene_settings usando sua posição de olho. Colisores e configurações
retornados são emprestados e só permanecem válidos enquanto a cena existir.

## Formatos e limites

Todos os formatos são little endian, com offsets e tamanhos exatos
validados antes de criar recursos. Não contêm ponteiros nem handles GXM.

| Arquivo | Estrutura |
| --- | --- |
| F5P1 | Header de 64 bytes, registros de assets de 128 e cenas de 112 |
| F5S1 | Header de 64, settings de 320, materiais de 64, nós de 160 e referências de áudio de 32; v2 acrescenta vínculos de comportamento de 64 bytes |
| F5M1 | Superfície estática já documentada no manual de sistemas |
| F5A1 | Magic, versão, frames e canais em quatro u32; depois PCM16 a 48 kHz |

F5P1 guarda budgets, FPS, cena padrão, IDs, tipos, paths, CRCs e custos. Um
alias só aponta para um registro canônico anterior de dados idênticos. F5S1
guarda câmera/ambiente/luzes, hierarquia e referências. Campos reservados e
flags desconhecidas são rejeitados. CRC detecta corrupção acidental; não é
assinatura digital nem um sistema de confiança para conteúdo malicioso.

F5S1 aceita versões 1 e 2. O cooker usa v1 sem comportamentos e v2 quando
existem vínculos. Os demais formatos permanecem v1. Cada nó pode declarar
`behaviors`, com type, params, events e enabled; listas de prefab e instância
são concatenadas. Registre os tipos C com five_project_register_behavior ou
five_project_register_builtins antes de iniciar cenas. Na atualização da cena
ativa, chame five_scene_tick para executar a lógica e sincronizar transformações,
renderização e colisores. O exemplo usa UP para enviar um evento de visibilidade.
Veja os contratos e exemplos em [Entidades e comportamentos](ENTIDADES-COMPORTAMENTOS.md).

| Capacidade | Limite |
| --- | --- |
| Projetos abertos | 4 |
| Assets/cenas por projeto | 128 registros lógicos / 32 cenas |
| Cenas simultâneas por projeto | 4, incluindo staging e falhadas ainda não liberadas |
| Nós/materiais/áudios por cena | 256 / 64 / 32; no máximo 16 autoplay |
| Comportamentos/eventos/timers por cena | 256 / 128 mensagens enfileiradas / 64 timers |
| Luzes locais | 4 |
| Metadados de projeto ou cena | Até 64 KiB e dentro do budget de streaming |
| Recursos GPU | Continuam sujeitos aos pools globais da engine e à memória física |

Os budgets do projeto controlam a união dos assets referenciados por suas
cenas, incluindo cargas ainda pendentes. Não incluem todos os objetos externos,
memória do driver ou descrições CPU. A cena inteira fica residente; este formato
não configura automaticamente células de streaming espacial. Para mundos
grandes, a aplicação ainda organiza partições/células com as APIs existentes.

## Validação e pendências

Registro desta implementação: [VALIDACAO-PROJETOS.md](VALIDACAO-PROJETOS.md).

Há testes host de determinismo, mudanças incrementais, dependências, aliases,
OBJ multimaterial, prefabs, entradas inválidas e budgets. Testes ARM exercitam
os decoders reais, CRC, hierarquia/colisores, compartilhamento, cancelamento,
falha parcial, referência de áudio e balanceamento de alocações.

O teste no Vita3K carrega arquivos reais, troca cenas repetidamente, confere
memória compartilhada e áudio, rejeita uma cena corrompida sem perder a atual
e verifica que fechar o projeto zera os recursos que ele possui. Isso não
substitui medir uploads/decodes e cenas grandes no Vita físico.

Editor visual, glTF/FBX, rigs/clips cozinhados, VM de scripts,
particionamento espacial automático, hot reload e empacotamento externo de
produção permanecem fora desta etapa. O que já existe é uma base funcional
de projetos/cenas por arquivos, não um editor ou uma VM de comportamentos.
