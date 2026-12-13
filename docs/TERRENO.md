# Terreno em movimento

A API `five_terrain.h` é opcional. A aplicação fornece uma grade regular XZ
com uma superfície de altura única. O carregador anterior de células continua
disponível. O exemplo em `examples/terrain.c` usa uma biblioteca procedural
criada por `tools/terrain_fixture.py`.

## Ciclo de vida

1. Inicie o serviço de leitura, crie o mundo e carregue as superfícies e
   materiais de cobertura. Mantenha esses recursos, o nome do arquivo, as
   alturas e os descritores vivos até o encerramento.
2. Chame `five_terrain_init` uma vez em uma instância livre. O retorno zero
   indica falha de configuração. Cada recurso precisa caber individualmente
   no orçamento. Reserve espaço adicional para manter as duas versões
   durante uma substituição e para os recursos da aplicação.
3. Em update, chame `five_terrain_update` com a posição de interesse.
   A janela de até 7 × 7 acompanha a célula central. As coordenadas da
   grade são relativas a origin. Fora do catálogo a última janela permanece.
4. Desenhe com `five_world_draw`. A visibilidade usa os limites locais de
   cada célula, que devem incluir todos os níveis. Reserve até 49 entidades.
5. Chame `five_terrain_shutdown` antes de destruir a cobertura, o mundo e
   o serviço de leitura. As funções de ciclo de vida pertencem à thread
   principal, fora do desenho.

## Conteúdo e orçamento

Cada entrada em ordem de linha tem um SLOD fornecido pela aplicação e duas
faixas de arquivo, HD e LOD. Cada faixa contém uma malha F5M1 terminando em
múltiplo de quatro bytes e pixels RGBA8 quadrados, sem cabeçalho adicional.
O lado é múltiplo de oito. O CRC32 cobre a faixa inteira. O refinamento usa
material opaco de duas faces. Arestas compartilhadas precisam coincidir
entre os níveis. O exemplo mantém essas bordas planas.

A distância é medida até a borda mais próxima do bloco em XZ. A histerese
amplia os limites na saída. Os pedidos e as promoções priorizam a menor
distância, com até quatro referências de leitura pendentes. A ordem de
conclusão do worker pode variar. Cada atualização promove no máximo uma
malha ou uma textura. A mudança visível só ocorre depois que o par estiver
pronto. A troca é direta, sem interpolação. Uma falha mantém a representação
anterior até mudar de alvo ou sair da janela.

Os orçamentos de malhas e texturas são independentes e arredondam por página
de 4096 bytes. A contagem inclui a malha em preparação. A cobertura emprestada,
as alturas, os descritores, os recursos aguardando a GPU e as alocações do
driver ficam fora desses totais. O limite por atualização é em bytes, sem
garantia de tempo. Com pressão de memória, o detalhe distante cede lugar à
cobertura. Sem espaço para troca, o refinamento pode ficar bloqueado.
O catálogo e as alturas ainda ficam em RAM. Uma região com muitas malhas de
cobertura distintas exigirá paginação ou agrupamento para caber no limite
global de 255 malhas.

## Apoio e telemetria

`five_terrain_ground` retorna altura e, opcionalmente, normal para uma
posição XZ. As alturas usam linhas de subdivisions + 1 amostras por lado.
A diagonal vai de (+X, 0) a (0, +Z). A consulta interpola o triângulo correto
independentemente da representação gráfica. Os limites máximos são exclusivos.

`five_terrain_step` aplica o movimento e a gravidade de FiveCharacter,
verifica o trajeto em intervalos de até meia subdivisão e limita o degrau.
O corpo permanece inalterado se a consulta falhar. O apoio usa o centro dos
pés. Pontes com duas superfícies sobrepostas, paredes, túneis e varredura
completa de cápsula requerem um sistema de colisão adicional.

`five_terrain_stats` entrega a última amostra publicada em update. O objeto
terrain de /status inclui os níveis residentes, pedidos, bytes de detalhe,
trocas, liberações, erros, consultas e falhas de apoio. gaps conta falhas ao
adicionar uma entidade de cobertura. O relatório também examina imagens.

## Teste reproduzível

Use a ponte compatível com Immediate descrita em [Operação](OPERACAO.md).

```powershell
python -B tools/build.py --benchmark terrain
python -B tools/smoke_vita3k.py --benchmark terrain --exe $exe --firmware $firmware
python -B tools/terrain_report.py
python -B tools/clean_validation.py
```

O ensaio percorre ida e volta em 35 segundos numa grade 32 × 32 de blocos de
400 metros, com 16 variantes reutilizadas. O campo de visão ortográfico cobre
2 km de largura. Há 150 m para HD, 630 m para LOD e 50 m de histerese.
A mediana usa as janelas de um segundo após a primeira. Os picos de memória
são amostrados. São verificadas cinco capturas de 960 × 544. A cena exercita
o apoio de um corpo sem modelo visual, sem edifícios, HDR, água ou sombras.
