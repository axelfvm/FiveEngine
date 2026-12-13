# Catálogos externos

A API de five_bundle.h lê JSON compacto do publicador pc-five-direct-1. O aplicativo informa o identificador de formato esperado. O modo FIVE_BUNDLE_PLAY exige runtime_ready verdadeiro. FIVE_BUNDLE_INSPECT permite examinar publicações incompletas sem iniciar o jogo. A abertura verifica o selo SHA-256 do catálogo, os nomes por conteúdo e as dependências em ordem de publicação. O selo detecta corrupção, sem autenticar a autoria.

## Uso

1. Reserve um buffer para o manifesto e uma arena de FiveBundleToken, com 12 bytes por token em ARM. Mantenha ambos intactos durante as consultas. A profundidade máxima é 40. Falta de espaço faz a abertura falhar.
2. Use five_bundle_load fora do desenho para ler manifest.json na raiz configurada ou five_bundle_open para dados já em memória. Consulte uma tarefa e um papel com five_bundle_file.
3. Para cidades, five_bundle_city preenche o arquivo, a origem, a grade e o limite de envio. Configure near_distance, mid_distance, hysteresis, mesh_budget e texture_budget antes de chamar five_city_init com o streaming ativo. Mantenha o FiveBundleCity no mesmo endereço até five_city_shutdown. O streamer confere CRC por intervalo. Ele dispensa a leitura integral do arquivo e por isso não verifica seu SHA-256 completo na abertura.
4. Para arquivos pequenos, five_bundle_read usa o buffer do chamador e verifica tamanho e SHA-256. Quando os dados já estão em memória, os decodificadores também fazem essa verificação. five_bundle_pcm devolve uma visão emprestada de PCM16 a 48 kHz e requer alinhamento de dois bytes. five_bundle_water e five_bundle_lights copiam configurações validadas.
5. five_bundle_component usa uma arena separada e confere o rodapé F5X1, o tipo da raiz e os intervalos únicos com SHA-256. Mantenha o arquivo e a arena intactos durante a leitura das páginas. Esqueletos e animações ainda aguardam instanciação. Scripts e relatórios podem ser verificados como bytes. Nenhum script é executado.

## Páginas F5X1

Use five_bundle_collision em um componente de colisão ou de cena. Informe os buffers de triângulos e caixas e suas capacidades em elementos. Em caso de falha, descarte o conteúdo dos buffers. Após sucesso, os dados independem do componente. five_bundle_support recebe X, Z e altura limite locais. A consulta percorre os triângulos, ignora paredes verticais e devolve a maior altura elegível, o índice da face original e seu material. As caixas ficam separadas. A consulta ainda não controla o movimento do jogador.

Para uma cena, inicialize FiveBundleSurface com zeros. Passe a five_bundle_surface o identificador da célula, o nível de detalhe de 0 a 2 e o índice do pacote dentro do grupo surface de bucket zero. Reserve três vértices e três entradas de índice por triângulo, até 65535 vértices por pacote. Reserve um uint32_t por pixel da textura base. O resultado pode ser usado em five_surface_draw com a translação da célula. Chame five_bundle_surface_release fora do desenho quando terminar.

As superfícies opacas aceitam uma textura difusa DDS de 32 bits RGBA/BGRA ou DXT1, DXT3 e DXT5 com UV0, normais e Colour0 ausente ou branco. Por padrão a CPU expande o nível selecionado para RGBA8. Com native_bc ativo, superfícies opacas em DXT1, DXT3 ou DXT5 com ambos os lados em potências de dois e pelo menos quatro pixels usam UBC1, UBC2 ou UBC3 no GXM. A CPU ainda valida a opacidade dos blocos. Pixels transparentes, DX10, materiais especiais e matrizes não contíguas continuam fora deste caminho. Os blocos de uma textura podem estar separados.

## Leitura por intervalos F5X1

Para arquivos externos, obtenha FiveBundleFile pelo catálogo e chame five_bundle_index_load antes da simulação. A abertura síncrona lê os 12 bytes finais e o JSON do rodapé. O adaptador five_bundle_index aceita uma função de leitura exata por deslocamento. Mantenha o descritor do arquivo, os tokens e o rodapé intactos até encerrar a janela. Para componentes externos, use a API de janela com five_stream_start ativo. As funções de decodificação avulsa continuam destinadas a componentes completos em memória.

O leitor valida a estrutura do rodapé e o SHA-256 dos blocos solicitados. A leitura parcial pressupõe um rodapé confiável. A verificação integral do arquivo continua disponível em five_bundle_component. A fila da plataforma conserva dados recentes dentro do limite definido em five_stream_start. Uma operação pode manter até 16 intervalos ativos. O conjunto de dados de um pacote deve caber simultaneamente no orçamento de leitura. A hash e a decodificação são calculadas durante a atualização.

## Carregamento de células F5X1

1. Zere FiveBundleStream e preencha FiveBundleGrid com a origem, dimensões, tamanho da célula, distâncias, histerese e buffers. Use a mesma grade da preparação. A distância final chega a três vezes o lado da célula. A janela tem lado igual a 2 vezes o arredondamento para cima de far_distance / size, mais 1.
2. Reserve uma fatia de triângulos e caixas por posição da janela, inclusive nas bordas. Informe os limites por fatia e as capacidades totais em elementos. Mantenha os buffers e o mundo válidos até five_bundle_stream_shutdown.
3. Chame five_bundle_stream_init e, antes de cada desenho, five_bundle_stream_update com a posição de foco. A seleção considera a distância horizontal até a borda da célula. O carregador aceita até 16 pacotes opacos por nível e prepara no máximo um por chamada. A troca ocorre quando o conjunto inteiro estiver pronto. A aplicação continua usando five_world_draw e deve reservar espaço para o nível em preparação.
4. Consulte five_bundle_stream_support em coordenadas mundiais. A colisão independe do detalhe visual. A busca cobre as células residentes com triângulos, inclusive nas emendas. O retorno zero indica falta de apoio confirmado. Não use uma altura arbitrária quando uma célula ainda estiver pendente.
5. Uma falha interrompe a tentativa daquele nível e preserva a malha anterior. Consulte errors, skipped, loads, swaps e evictions. Use five_bundle_stream_retry após corrigir a causa. Grupos sem suporte são contabilizados em skipped. Finalize fora de um passe de desenho.

### Orçamentos e previsão

- Para acesso direto por célula, forneça index e index_capacity com uma entrada FiveBundleCellIndex por coluna e linha. Sem esse vetor, a consulta percorre o mapa de chaves. Reserve um vetor exclusivo por janela.
- texture_budget limita o custo estimado dos pixels residentes com alinhamento de linha e de página. Zero seleciona 8 MiB. O limite exclui metadados do driver, recursos aguardando a GPU e buffers de trabalho. Há 96 entradas por janela. Superfícies de uma mesma textura e mip compartilham o recurso. A troca exige espaço para o nível anterior e o novo. Quando o limite é atingido, sai a entrada sem referências usada há mais tempo.
- HD, LOD e SLOD usam os níveis 0, 1 e 2, limitados aos registros Level existentes. Sem registros, usa-se o nível base. O leitor solicita os blocos que contêm o cabeçalho e o nível escolhido. Um bloco pode conter mais de um mip.
- Após a atualização, five_bundle_stream_predict aceita foco, velocidade mundial por segundo e horizonte em segundos. Quando ocioso, o leitor antecipa colisão e geometria de uma célula externa, com até quatro pedidos e um quarto do orçamento de leitura. Horizonte zero cancela a previsão. Pedidos exclusivos em fila podem ser descartados. Uma leitura já iniciada termina no trabalhador.
- Observe pending, requests, requested_bytes, cancelled, prefetch_requests, texture_uploads, texture_hits, texture_evictions e texture_bytes. Os pedidos podem ser satisfeitos pelo cache. Encerre a janela antes de five_stream_shutdown.

## Teste

Execute python -B tools/check_bundle.py para o teste isolado ou python -B tools/check.py para a suíte completa. O teste usa código ARM no Unicorn, leitura de intervalos pelo hospedeiro e simulação dos recursos de GPU. A grade de três células exercita o carregador de cidade, a validação CRC e a troca dos níveis HD, LOD e SLOD. Esses testes não medem desempenho gráfico.

## Perfil de desenho da cidade

Ative compact_vertices em FiveBundleGrid para usar vértices de 20 bytes nas superfícies estáticas. As posições continuam em float32, as normais usam S8N e as UV usam U16N. A API five_surface_compact conserva o formato de 32 bytes quando as coordenadas UV ou normais ficam fora da faixa representável. As malhas animadas e de água continuam com os formatos anteriores.

Para selecionar o detalhe por tamanho aparente, configure hd_pixels, lod_pixels e pixel_margin e chame five_bundle_stream_camera antes de five_bundle_stream_update. Informe a posição do olho, o campo de visão vertical em radianos e a altura em pixels. A estimativa usa uma esfera de referência por célula, com diâmetro igual ao lado da célula. A distância de residência continua relativa ao foco.

Para preparar em paralelo, crie um FiveDrawWorker e chame five_draw_worker_begin após atualizar a cena. O trabalho é dividido em três: a thread que chama begin prepara os slots 0, 3, 6…, e duas tarefas do sistema de tarefas (workers nos núcleos de usuário 1 e 2) preparam os demais; as três listas são ordenadas e mescladas em tempo linear. Na thread de desenho, chame five_draw_worker_finish e five_draw_submit. Preserve o mundo, as poses e os volumes até a submissão. Destrua o trabalhador antes de liberar o mundo. Para a alternativa serial use five_draw_prepare e five_draw_submit.

Use apenas caixas internas a superfícies opacas realmente presentes na cena. A oclusão usa oito segmentos da câmera aos cantos dos limites transformados do objeto. Um mesmo volume precisa bloquear todos, além do plano próximo. Omita volumes em aberturas ou onde falte a geometria que deveria cobri-los. Câmeras ortográficas mantêm somente o recorte pelo campo de visão.

### Teste de carga

Compile com python -B tools/build.py --benchmark district. Use a ponte Immediate documentada em OPERACAO.md e execute tools/smoke_vita3k.py com --benchmark district e --stress 0, 100, 250 ou 500. Repita 250 com --serial. As cargas adicionais subdividem uma cobertura indexada usada em 25 prédios. Outros 25 painéis internos exercitam a oclusão. As posições acompanham a rota em passos de 80 m. A contagem de triângulos corresponde ao envio antes da rasterização. Cada amostra de FPS cobre cerca de um segundo.

Com o emulador encerrado, execute python -B tools/clean_validation.py --district profile entre rodadas. Ao concluir use python -B tools/district_report.py, depois python -B tools/clean_validation.py --district final e a limpeza normal da amostra. A biblioteca, os relatórios e as capturas permanecem em build.

### Chamadas com geometria fixa

Na mesma compilação de district, execute uma rodada por valor de `--calls` (50, 100, 200, 500 e 1000) com `--stress 250`, em paralelo com o trabalhador de seleção padrão. Use uma sessão por vez e a limpeza de perfil entre rodadas. Execute `python -B tools/district_report.py --calls` antes da limpeza final para validar e gerar `build/draw-calls-summary.json`.

Após o aquecimento, a cidade consome parte dos 250.000 triângulos por quadro. As coberturas completam o total com grades indexadas. A opção divide essas grades em intervalos contíguos sem trocar o material. O contador inclui a cidade e verifica as chamadas de superfície e os triângulos enviados ao GXM a cada quadro. O teste mede o custo de dividir a geometria com reaproveitamento de estado. Objetos com materiais distintos exigem outra medição. As medianas excluem a primeira janela e as que atravessam o início ou o fim do movimento.

### Materiais e texturas com 200 chamadas

Use a mesma compilação e a ponte Immediate do distrito. Em cada rodada mantenha `--benchmark district --stress 250 --calls 200` e acrescente uma das opções abaixo. Limpe o perfil entre sessões conforme descrito acima.

- `--palette 1 1`
- `--palette 24 24`
- `--palette 8 1`
- `--palette 24 8`
- `--palette 24 1`
- `--palette 24 24 --grouped`
- `--palette 1 1 --repeat`

Execute `python -B tools/district_report.py --materials` para validar as sete sessões e gerar `build/materials-summary.json`. Use a limpeza final do distrito após a validação.

A paleta substitui os materiais renderizados em toda a cena após o aquecimento. A cidade mantém seu carregamento normal. As texturas adicionais são padrões BC1 residentes de 128 × 128, com 8 KiB de blocos cada. Os materiais opacos variam a cor e usam o mesmo shader. O contador de trocas compara a textura selecionada entre chamadas consecutivas no quadro, sem contar o primeiro vínculo. O GXM recebe o comando de vínculo em todas as chamadas. O modo agrupado atribui materiais a intervalos consecutivos em vez de alternar a cada chamada. Preserva a ordem da geometria e das matrizes, mas muda quais superfícies recebem cada cor. O teste não mede o custo de ordenar objetos, trocar shaders ou ler texturas grandes do armazenamento.

### Resolução de texturas residentes

Na ponte Immediate do distrito use `--benchmark district --stress 250 --calls 200 --palette 24 24` e varie `--tile-size` na ordem 128, 1024, 64, 512, 256, 128 e 1024 com `--repeat` nas duas últimas sessões. Limpe o perfil entre rodadas e execute `python -B tools/district_report.py --texture-sizes` antes da limpeza final. O resumo fica em `build/texture-sizes-summary.json`.

Cada textura representa o mesmo padrão de 32 × 32 células no espaço UV em todas as resoluções. As fases diferem entre as 24 texturas. A amostra cria os blocos BC1 em memória antes do percurso e reutiliza o mesmo buffer temporário para gerar todas as texturas. As 200 chamadas alternam materiais e fazem 199 trocas de textura por quadro. O tamanho informado corresponde aos blocos BC1 de um nível, sem alinhamento do alocador, recursos da cidade ou memória do emulador. A medição cobre o desenho com as texturas já carregadas. Não avalia leitura do cartão ou perda de detalhe ao reduzir imagens reais.

### Iluminação do distrito

Defina FIVE_CG_COMPILER com o caminho do compilador Cg e use `python -B tools/build.py --benchmark district --effects`. O programa de fragmentos de diagnóstico é compilado em build/shaders a partir de surface_f e do trecho em examples/district_effects.cg. A biblioteca padrão continua usando os programas normais. Na ponte Immediate use `--benchmark district --stress 250 --calls 200 --palette 24 24 --tile-size 256` e altere `--effect` entre sun, combined, texture, normal, shadow, lights e sun com `--repeat` na última sessão. Após a limpeza de cada perfil, execute `python -B tools/district_report.py --effects` com Pillow instalado. O relatório effects-summary.json inclui a diferença média absoluta de RGB contra o sol nos dois pontos parados.

O mesmo shader executa uma saída antecipada para textura com cor, sem iluminação. Os demais modos incluem sol e ambiente. O mapa de normais RGBA de 256 × 256 é compartilhado e usa uma base calculada a partir da normal geométrica. As quatro luzes pontuais acompanham a câmera. O mapa de sombras de 512 × 512 usa PCF e intervalo nominal de 15 Hz. A matriz muda a cada 50 m e força atualizações adicionais. Os blocos da cidade projetam sombras. Os painéis sintéticos subdivididos só participam do passe principal. A contagem de 200 chamadas e 250 mil triângulos vale para o passe principal, com chamadas de sombra medidas à parte. O tempo de envio inclui o passe extra e suas esperas. As medições do emulador incluem custos de tradução e sincronização.

### Fila do distrito

Com a ponte Immediate e a compilação `--benchmark district --effects` prontas, use `python -B tools/district_suite.py --exe build/mcp-probe/Vita3K.exe --firmware CAMINHO_DO_PERFIL`. A fila usa uma sessão por vez e remove o perfil descartável após cada sucesso. Em caso de erro, preserva o perfil para diagnóstico. Depois de verificar a sessão encerrada e limpar o perfil com o comando documentado, use `--start CASO` para retomar com a mesma compilação. O relatório valida as assinaturas do executável e do pacote e grava district-suite-summary.md e district-suite-summary.json. Faça a limpeza final após validar a fila.

Os cinco casos geo medem 250 mil, 500 mil, 750 mil, 1 milhão e 2 milhões de triângulos enviados em 200 chamadas principais. As grades densas são subdivididas em faixas contíguas com transformações próprias quando ultrapassam o limite da malha. Isso também pode afetar o reaproveitamento de matrizes. O teste não aumenta a quantidade de prédios. O percurso de 2 km usa velocidade de 100 m/s, exceto stream, que usa 50 m/s. O carregamento usa os dados sintéticos locais do emulador.

Alpha adiciona 16 cartões com recorte e 16 translúcidos. Skin acrescenta 16 figuras de 1.920 triângulos enviados, com dez articulações e um peso por vértice. As poses são calculadas na CPU e a deformação ocorre na GPU. Essas figuras e os cartões acompanham a câmera para manter a carga visível e não projetam sombras. Full combina as cargas extras com geo500. As chamadas e os triângulos das sombras ficam fora dos totais do passe principal.

### Distrito externo de validação

A opção `tools/build.py --benchmark district --demo-stdin` recebe pelo fluxo binário padrão uma linha JSON DEMO1 com synthetic=true, tamanho size, sha256 e report.ok=true, seguida de um único componente F5X1. A cena deve ser uma grade 13 × 7 com células de 400 m, origem zero, piso plano com dois triângulos de colisão por célula e materiais opacos. Use apenas entradas de teste confiáveis. O índice e a arena de tokens têm dimensões calculadas na compilação. O pacote de teste usa um vínculo para o componente no perfil do emulador.

Execute o teste district com a ponte Immediate sem carga artificial. O comando `python -B tools/district_report.py --converter` compara os picos da rota com as estimativas e grava district-converter-summary.json. As contagens de superfícies residentes incluem objetos fora do enquadramento. A contagem com preparação também inclui os pacotes temporários de uma troca de LOD. A métrica de texturas ativas conta as entradas com referências, sem as entradas ociosas do cache. A validação não ativa o modo de jogo do catálogo.

### Bateria de camadas sintéticas

O exemplo district com --demo-stdin aceita um bloco LAB1 opcional no início do mesmo F5X1. O cabeçalho layers informa bytes, sha256 e records. A recepção verifica o intervalo no índice e seu resumo antes da compilação. O exemplo é restrito a entradas sintéticas confiáveis no modo de inspeção.

Com a versão Immediate da ponte pronta e o pacote de exemplo compilado, execute na raiz da engine o comando abaixo com o executável e o perfil de firmware locais.

```powershell
python -B tools/layer_suite.py --exe build/mcp-probe/Vita3K.exe --firmware <perfil>
```

A bateria percorre 2 km a 100 m/s, com alcance de 1 km e resolução 960 × 544. A cidade usa seleção espacial e carregamento progressivo. Os cinco grupos extras ficam residentes e acompanham a câmera para manter a carga prevista durante a rota. Os bonecos compartilham uma pose animada e fazem um desenho por instância. Não há simulação de multidão. O exemplo não mede seleção espacial nem troca de LOD desses cinco grupos. As estimativas de residência do distrito abrangem só a cidade.

O script testa controle, emissão, recorte alfa, transparência, personagens, geometria densa e conjunto. Repete emissão e controle em ordem inversa. Cada execução valida os contadores e limpa o perfil após sucesso. Para retomar uma execução interrompida, feche o emulador privado, limpe seu perfil com tools/clean_validation.py --district profile e use --start com o nome do caso. A consolidação em build/district-layers-summary.json exige hashes idênticos, 35 amostras por execução e diferença de pixels em duas capturas estacionárias para cada camada ativa. O cálculo em movimento inclui apenas janelas inteiras entre 7 e 27 segundos. O campo delta_ms compara os inversos das medianas de FPS com o primeiro controle.

### Rota com posições por célula

O cabeçalho DEMO1 com placement_sha256 identifica um intervalo adicional de 91 páginas de 1 KiB depois de LAB1. Cada página traz 64 posições fixas no mundo. O exemplo carrega a página quando a célula correspondente tem superfícies disponíveis e libera o espaço para reutilização quando ela sai. Em memória há 49 posições de página. Os cinco protótipos compartilham recursos de GPU durante a sessão. Cada personagem visível amostra a animação com fase e velocidade próprias. Os vidros são ordenados do mais distante para o mais próximo. Os níveis de detalhe reduzem a densidade das instâncias. O suporte é consultado no foco da câmera sobre terreno plano.

Após uma compilação --benchmark district --demo-stdin com esse cabeçalho, use a ponte local.

```powershell
python -B tools/smoke_vita3k.py --benchmark district --layer dynamic --exe build/mcp-probe/Vita3K.exe --firmware <perfil>
python -B tools/dynamic_report.py
```

A sessão usa 170 amostras. O relatório em build/district-dynamic-summary.json separa janelas inteiras por etapa. A câmera fica na rua até o fim do trecho de 60 km/h e sobe nas etapas seguintes. Os FPS entre etapas refletem também essa mudança de enquadramento. velocity é a velocidade longitudinal em m/s e speed é o parâmetro legado da rota simples. settle_us mede o maior tempo acumulado de estabilização das células após um salto. A verificação de memória compara malhas, texturas e streaming em quatro voltas, sem medir toda a memória do processo. Após verificar o relatório e as capturas, aplique a limpeza do distrito.
