# ElectriCAD Libre

Plugin experimental para o **LibreCAD 2.2.1.5 (Windows 64 bits)**. Permite lançar pontos elétricos em plantas DXF, configurar circuitos e quadros, desenhar a fiação na planta e gerar um quadro de cargas com diagrama unifilar.

## Recursos

- Uma única entrada **Elétrica — Central ElectriCAD** no menu Plugins; a Central usa navegação lateral por etapas, indica o próximo passo, mostra o andamento do projeto e reúne tabelas pesquisáveis, quadro e biblioteca de símbolos.
- Lista dinâmica de circuitos C1, C2 e seguintes, com carregamento da configuração salva.
- Abertura da configuração elétrica quando um circuito novo é usado.
- Edição e exclusão dos pontos já lançados, com reconstrução da camada gráfica para remover completamente o símbolo.
- Hierarquia de quadros: QGBT, quadros por pavimento e subquadros, com validação da árvore.
- Prancha e carimbo nos formatos da série A, com escala e dados do projeto.
- Memorial descritivo em ODT ou HTML, montado com os dados do desenho e o resultado das análises, com as pendências reunidas no fim.
- Persistência dos dados no próprio DXF.
- Regeneração do traçado e do quadro após alterações.
- Percursos manuais de eletrodutos, persistidos no DXF e editáveis sem alterar os pontos.
- Traçado automático que contorna reentrâncias por dentro do ambiente, quando há contorno fechado.
- Caixas de passagem por circuito, usadas como nós automáticos de distribuição.
- Verificação de consistência com erros, atenções e informações organizados por circuito e grupo.
- Movimentação de pontos diretamente na planta, com recálculo automático da fiação.
- Cópia sequencial de pontos para lançar rapidamente elementos com as mesmas propriedades.
- Rotação visual dos símbolos para alinhamento com paredes e ambientes.
- Legenda elétrica automática formada somente pelos símbolos usados na planta.
- Exportação de relatório CSV com quadro, circuitos, pontos, eletrodutos e verificação do projeto.
- Lista automática de materiais com componentes, proteções e comprimentos estimados, incluindo os desníveis verticais de cada ponto.
- Cadastro de ambientes e atribuição de vários pontos diretamente na planta.
- Detecção de ambientes a partir de textos TEXT/MTEXT da planta, com proximidade, confiança, seleção manual e nomes personalizados.
- Atribuição automática dos pontos pelo contorno fechado que os contém, com filtro de camada, prévia e tratamento de ambiguidades.
- Criação interativa de contornos fechados pela marcação dos cantos internos dos ambientes, com prévia de área e perímetro.
- Exclusão segura dos contornos criados pelo plugin, por clique interno e confirmação das medidas.
- Medição automática de área e perímetro pelas linhas das paredes ou por polilinhas fechadas, com conversão de unidade, filtro por camada e prévia selecionável.
- Etiquetas automáticas de área e perímetro junto aos nomes dos ambientes, atualizáveis sem duplicação.
- Verificação assistida por ambiente, com área, perímetro, mínimos de iluminação e TUG, cargas de referência e CSV.
- Sugestão automática de circuitos com prévia, separação por uso e carga, equipamentos dedicados e preservação dos grupos de comando.
- Atribuição de circuito em lote, com atualização das ligações e percursos manuais.
- Análise de queda de tensão acumulada, somando alimentador e circuito, por momento de corrente e com reatância.
- Dimensionamento assistido de cabos e disjuntores, com fator de correção calculado por temperatura ambiente e agrupamento contado na planta.
- Dimensionamento de eletrodutos por trecho, com taxa de ocupação, DN sugerido e exportação CSV.
- Cálculo de demanda e simultaneidade por categoria, com correntes por fase e sugestão do disjuntor geral.
- Dimensionamento de eletrodutos com agrupamento de circuitos que compartilham o mesmo percurso.
- Dimensionamento do alimentador a partir da demanda, com disjuntor geral, seções de fase, neutro e PE, capacidade corrigida e queda de tensão.
- Entrada de serviço enquadrada pela tabela de categorias da concessionária, com disjuntor, ramal e eletroduto do padrão e a verificação do alimentador que sai dele.

## Pontos e símbolos

Tomadas:

- baixa, com triângulo vazio;
- média, com triângulo meio preenchido;
- alta, com triângulo preenchido;
- no piso, com triângulo dentro de um quadrado.

As tomadas na parede incluem a caixa de ligação e a haste. A potência aparece em VA sobre o triângulo e o circuito abaixo, no formato `-1-`. Novas tomadas usam VA; iluminação e equipamentos usam W.

Iluminação:

- ponto no teto;
- arandela ou ponto na parede;
- luminária linear.

Interruptores:

- uma seção: círculo vazio;
- duas seções: círculo dividido em duas partes;
- três seções: círculo dividido em três partes;
- paralelo/three-way: círculo preenchido;
- intermediário/four-way: círculo meio preenchido.

Caixas de passagem:

- símbolo quadrado com diagonais e identificação CP;
- não acrescentam potência nem ponto de utilização ao quadro de cargas;
- podem ser lançadas pelo comando **Elétrica — Inserir caixa de passagem**.

Equipamentos:

- carga específica/TUE;
- chuveiro;
- ar-condicionado;
- motor.

A biblioteca de interruptores reproduz a simbologia predial clássica da ABNT NBR 5444:1989. Essa edição foi cancelada em 2014; por isso a interface identifica os símbolos como clássicos. A simbologia e as notas do projeto devem ser conferidas e adaptadas pelo responsável técnico.

## Ambientes do projeto

Cada ponto elétrico pode receber um ambiente, como **Cozinha**, **Banho 1** ou **Banho 2**, na janela de inserção ou edição. O nome fica armazenado junto ao ponto no DXF e é preservado ao copiar, mover ou girar o símbolo.

Para classificar vários pontos de uma vez, use **Elétrica — Atribuir ambiente**:

1. Escolha um nome existente ou digite um novo.
2. Clique em cada tomada, luminária, interruptor, equipamento ou caixa daquele ambiente.
3. Pressione **Esc** para concluir.

O ambiente aparece na tabela de pontos da Central. O relatório CSV cria uma seção **AMBIENTES** com quantidade de pontos, circuitos e cargas, enquanto a lista de materiais separa os componentes por ambiente. Pontos de versões anteriores continuam válidos e aparecem como **Sem ambiente** até serem classificados.

## Detecção dos ambientes escritos na planta

Use **Elétrica — Detectar ambientes na planta** para aproveitar nomes que já existem no DXF. O plugin lê entidades **TEXT** e **MTEXT**, reconhece nomes residenciais como Cozinha, Sala, Quarto 1, Banho 1, Lavanderia, Corredor, Varanda e Garagem e relaciona cada ponto elétrico ao texto mais próximo.

A janela permite configurar a distância máxima na unidade do desenho e, quando necessário, acrescentar nomes como **Área gourmet**, **Ateliê** ou **Sala de jogos**. Por padrão, somente pontos ainda sem ambiente são analisados; desmarque essa opção para revisar atribuições existentes.

A prévia apresenta o ambiente atual, o sugerido, a distância, a camada do texto e o nível de confiança. Associações claras aparecem marcadas. Quando dois ambientes diferentes estão quase à mesma distância, a linha aparece amarela e desmarcada para revisão. Pontos fora do alcance não são alterados. Você pode marcar ou desmarcar cada linha antes de escolher **Aplicar selecionados**, ou exportar toda a análise em CSV.

A detecção usa a posição do texto e não interpreta paredes, portas ou os limites geométricos dos cômodos. Por isso, ajuste a distância e confira a prévia, principalmente em ambientes pequenos e textos próximos.

## Criação dos contornos dos ambientes

Use **Elétrica — Criar contorno de ambiente** quando a planta não tiver uma polilinha fechada no limite interno do cômodo. Escolha a unidade do desenho, clique sucessivamente nos cantos internos e pressione **Esc** depois do terceiro ponto. Também é possível concluir clicando novamente próximo ao primeiro canto.

Antes de desenhar, o plugin mostra a quantidade de cantos, a área, o perímetro e os nomes de ambientes encontrados dentro do contorno. Depois da confirmação, ele cria uma polilinha fechada na camada `ELECTRICAD_AMBIENTES` e restaura a camada que estava ativa. Repita o comando para os outros cômodos e execute **Medir ambientes**.

Para corrigir um limite, use **Elétrica — Excluir contorno de ambiente** e clique dentro dele. Quando há contornos aninhados, o menor é selecionado. A confirmação apresenta a área, o perímetro, os vértices e os textos internos. Somente polilinhas da camada `ELECTRICAD_AMBIENTES` podem ser removidas por esse comando; paredes e demais entidades da arquitetura não são alteradas. As medidas já gravadas no cadastro do ambiente permanecem disponíveis.

## Atribuição dos pontos pelos contornos

Depois de criar ou identificar os limites fechados, use **Elétrica — Atribuir ambientes por contorno**. Escolha a camada dos contornos e o plugin relacionará cada polilinha ao nome TEXT ou MTEXT que estiver dentro dela. Em seguida, cada tomada, luminária, interruptor, equipamento ou caixa de passagem recebe o ambiente do contorno em que está posicionado.

A prévia mostra o ambiente atual e o sugerido de cada ponto. Pontos fora dos contornos não são alterados; contornos com dois nomes diferentes e pontos no limite entre ambientes ficam desmarcados. Em contornos aninhados, o menor é usado. Por padrão, somente pontos ainda sem ambiente são analisados, mas a opção pode ser desmarcada para conferir e corrigir cadastros existentes.

Use de preferência a camada `ELECTRICAD_AMBIENTES`, criada pelo próprio plugin. Também é possível selecionar uma camada de polilinhas fechadas da arquitetura. **Exportar CSV** grava a análise sem modificar o desenho.

## Medição automática dos ambientes

Em **Central ElectriCAD → Ambientes → Medir ambientes**, escolha **Automático pelas linhas das paredes**, a unidade da planta e a camada que contém as faces das paredes. Cada cômodo precisa ter seu nome em TEXT ou MTEXT dentro dele. Não é necessário desenhar previamente uma polilinha fechada: o programa encontra os ciclos fechados nas linhas, divide junções e interseções e calcula a área e o perímetro do menor limite que contém o nome.

**Sugerir fechamento de vãos alinhados** permite ligar virtualmente dois trechos colineares separados por até 1,20 m, quando não há outra linha bloqueando o trecho. Isso ajuda em vãos de portas, mas não é reconhecimento semântico de portas: pode incluir outras aberturas. Os fechamentos aparecem em laranja tracejado na prévia. Os cômodos afetados ficam desmarcados e indicados para revisão; confira o contorno e marque apenas as medidas que deseja aplicar. Pequenas folgas de até 5 mm são unidas como tolerância de desenho. Esses valores são critérios geométricos do recurso, não regras de norma.

Selecione uma linha da tabela para aproximar o ambiente na prévia. Contornos com mais de um nome (como sala e hall integrados), contornos internos que possam representar pilares/ilhas e limites abertos também são sinalizados. Áreas de contornos internos não são descontadas automaticamente: a tabela indica **área bruta** e exige revisão nesses casos. Aberturas sem apoio colinear ou maiores que o limite permanecem abertas. Use **Criar contorno** para resolver ambientes que não puderem ser reconhecidos corretamente.

O reconhecimento automático lê LINE e os segmentos retos de polilinhas abertas ou fechadas da camada escolhida. Não interpreta blocos, hachuras nem paredes curvas; para arcos, use o modo de contornos fechados existentes. Ele não altera paredes, fecha portas no DXF nem grava polilinhas: os limites são reconstruídos para a medição e a prévia. **Aplicar selecionados** grava apenas área e perímetro dos ambientes. O limite é de 1200 segmentos, com proteção adicional para geometria muito fragmentada. Use uma camada dedicada à arquitetura para evitar que móveis sejam tratados como paredes.

O modo **Usar contornos fechados existentes** conserva a medição anterior. Para cada nome reconhecido, o plugin procura uma polilinha fechada ao redor do texto. Se houver contornos aninhados, escolhe o menor contorno válido que contém o nome.

Na configuração, escolha a unidade em que a planta foi desenhada: metros, centímetros ou milímetros. Também é possível limitar a leitura a uma camada, definir áreas mínima e máxima para descartar móveis e detalhes fechados e acrescentar nomes personalizados. Segmentos curvos das polilinhas entram no cálculo de área e perímetro.

A prévia mostra o ambiente, a camada do contorno, a quantidade de vértices, as medidas novas, as medidas atuais e a situação. Um contorno com dois ou mais nomes aparece amarelo e desmarcado. Depois de revisar, **Aplicar selecionados** grava as dimensões no DXF; **Exportar CSV** cria uma memória sem alterar o projeto.

No modo de contornos existentes, cada cômodo precisa de uma polilinha fechada no limite interno. O comando **Criar contorno de ambiente** continua disponível para marcar limites manualmente sem alterar as paredes.

## Etiquetas de área e perímetro na planta

Depois de gravar as medidas, use **Elétrica — Gerar etiquetas de ambientes**. O plugin relaciona cada cadastro de ambiente ao TEXT ou MTEXT correspondente e posiciona abaixo do nome uma anotação como `A=12,5 m²`. A configuração permite definir a altura na unidade do desenho e acrescentar o perímetro, produzindo por exemplo `A=12,5 m²  P=14 m`.

A prévia informa quantas etiquetas serão criadas e aponta ambientes medidos que não possuem texto correspondente. Ao confirmar, a camada `ELECTRICAD_ETIQUETAS_AMBIENTES` é substituída integralmente, evitando valores repetidos ou desatualizados. Textos da arquitetura e os dados armazenados no DXF não são alterados.
## Verificação de iluminação e tomadas por ambiente

Depois de atribuir os ambientes aos pontos, use **Elétrica — Verificar ambientes** ou o botão correspondente na Central. A janela reconhece nomes como **Cozinha**, **Banho 1** e **Banho 2**, permite corrigir a categoria e pede área e perímetro. Esses dados ficam armazenados no DXF.

O cálculo apresenta, para cada ambiente:

- pontos de iluminação e TUG já lançados;
- quantidades mínimas calculadas;
- carga de iluminação e de TUG usada como referência;
- situação atendida, quantidade faltante ou dimensão ainda pendente.

Os valores iniciais consideram um ponto de iluminação por ambiente; uma TUG para ambiente geral com até 6 m²; uma TUG a cada 5 m ou fração de perímetro nos ambientes gerais maiores; uma TUG a cada 3,5 m ou fração em cozinha, copa e área de serviço; e uma TUG em banheiro ou varanda. A carga de iluminação começa em 100 VA até a área-base de 6 m² e acrescenta 60 VA por incremento completo de 4 m². Para TUG de cozinha e serviço, as três primeiras usam 600 VA e as demais 100 VA; banheiro usa 600 VA e os demais ambientes 100 VA por ponto mínimo.

Área-base, incremento de área e espaçamentos ficam editáveis. Os critérios iniciais são apresentados no [Manual de Instalações Elétricas Residenciais da CEMIG, disponibilizado pelo CEFET-MG](https://sig-arquivos.cefetmg.br/arquivos/20231461211ada4603068544b77117974/Manual_de_Instalacoes_Eltricas_da_CEMIG.pdf). **Exportar CSV** grava as dimensões, parâmetros, contagens, cargas de referência e pendências. Confirme a edição normativa e os critérios adotados no projeto.

## Sugestão automática de circuitos

Use **Elétrica — Sugerir circuitos** depois de lançar os pontos e atribuir os ambientes. A primeira janela permite definir os limites de carga, o número inicial e a tensão. A prévia seguinte mostra os circuitos propostos e a mudança de cada ponto antes de gravar qualquer alteração.

O planejador organiza:

- luminárias e seus interruptores em circuitos de iluminação;
- TUG de ambientes gerais e banheiros em circuitos de tomadas gerais;
- TUG de cozinha, copa e área de serviço em circuitos separados;
- equipamentos de uso específico em circuitos individuais, quando essa opção estiver marcada;
- caixas de passagem no único circuito identificado no ambiente.

Os grupos de comando são preservados. Por exemplo, as luminárias da Cozinha, Banho 1 e Banho 2 podem usar S1, S2 e S3; os três interruptores recebem o mesmo circuito das respectivas luminárias. Um interruptor com vários grupos também impede que esses grupos sejam separados entre circuitos diferentes. Interruptores sem luminária correspondente e caixas em ambientes com vários circuitos aparecem como **Revisar** e mantêm sua atribuição atual.

Os valores iniciais são 1.200 VA para iluminação, 1.800 VA para TUG geral e 2.200 VA para TUG de cozinha/serviço. Eles são parâmetros de planejamento editáveis, não limites normativos fixos. Quando o quadro está configurado sem neutro, a sugestão oferece circuitos de 220 V em **2F+PE**; com neutro disponível, também pode usar 127 V em **F+N+PE**.

Ao escolher **Aplicar sugestões**, o plugin grava as configurações no DXF, atualiza os símbolos e conserva os eletrodutos manuais que ainda ligam pontos do mesmo circuito. A configuração inicial usa 1,5 mm² para iluminação e 2,5 mm² para os demais circuitos; execute **Dimensionar circuitos** depois para calcular e revisar cabos e disjuntores. **Exportar CSV** cria a memória do planejamento sem alterar o desenho.
## Atribuição de circuitos em lote

Use **Elétrica — Atribuir circuito** quando vários pontos já lançados precisam passar para outro circuito:

1. Escolha um circuito existente ou digite um novo identificador, como C4.
2. Se o circuito for novo, preencha sua configuração elétrica.
3. Clique em cada ponto que deve receber o circuito escolhido.
4. Pressione **Esc** para concluir.

A operação preserva o ambiente, o tipo de símbolo, a potência e o grupo de comando de cada ponto. A fiação, a legenda e o quadro são recalculados ao terminar.

Os percursos manuais ligados aos pontos selecionados passam para o novo circuito quando suas duas extremidades continuam formando uma ligação válida. Se apenas uma extremidade mudar e o percurso passar a ligar circuitos diferentes, esse percurso é removido e a fiação automática é recalculada.

## Rotação dos símbolos

Use **Elétrica — Girar ponto**, clique próximo ao símbolo e depois indique sua direção. O segundo clique define o ângulo a partir do centro do ponto; os snaps do LibreCAD podem ser usados para alinhar com uma parede horizontal, vertical ou inclinada.

A geometria da tomada, do interruptor, da luminária, do equipamento ou da caixa é girada. As anotações de circuito, potência e grupo permanecem horizontais para facilitar a leitura. O ângulo fica armazenado no DXF, aparece na tabela de pontos da Central e é preservado ao editar, mover ou copiar o ponto.

Projetos criados em versões anteriores são carregados com ângulo de 0°. A fiação e o quadro são recalculados após a rotação.

## Cópia sequencial dos pontos

Use **Elétrica — Copiar ponto**, clique próximo ao símbolo original e posicione quantas cópias forem necessárias. Pressione **Esc** para concluir.

Cada cópia recebe um identificador próprio e conserva tipo, símbolo, circuito, descrição, potência, escala e grupo de comando do original. A fiação e o quadro são recalculados uma vez ao terminar. Essa função é útil para repetir tomadas de um circuito, luminárias do mesmo grupo ou caixas de passagem.

Ao copiar interruptores, confira os grupos com **Verificar projeto**. Vários interruptores simples no mesmo grupo podem indicar que o comando deveria ser paralelo.

## Movimentação dos pontos

Use **Elétrica — Mover ponto** e clique próximo a uma tomada, luminária, interruptor, equipamento ou caixa de passagem. Depois indique a nova posição.

O ponto mantém seu identificador, circuito, descrição, potência, símbolo e grupo de comando. A camada gráfica é reconstruída para remover o símbolo da posição anterior. Se a fiação ou o quadro já estiverem desenhados, ambos são recalculados automaticamente. Os eletrodutos manuais continuam associados ao mesmo ponto e ajustam suas extremidades à nova posição.

Para reposicionar os quadros da fiação, execute novamente **Elétrica — Gerar fiação na planta** e indique a posição de cada quadro. As novas posições só são gravadas depois que todos os quadros forem indicados; pressionar **Esc** cancela a operação inteira.

## Circuitos, comandos e condutores

Em **Elétrica — Configurar circuitos**, selecione C1, C2 ou digite outro identificador. A janela permite definir descrição, tensão, fases, fator de potência, rendimento, disjuntor, seção e composição dos condutores.

Basta digitar o número do circuito: `7` ou `07` viram `C7`, aqui, em **Inserir ponto**, **Editar ponto** e **Atribuir circuito**. Outros nomes, como `ILUM`, ficam como foram digitados, em maiúsculas. Um circuito que já exista no projeto só com o número continua com esse nome, para que editar um ponto antigo não o troque de circuito; como `7` e `C7` aparecem iguais na planta, os dois `-7-`, a verificação do projeto avisa quando convivem.

No modo automático:

- monofásico com neutro e terra: F+N+T;
- bifásico: F+F+T, ou F+F+N+T quando o quadro tem neutro;
- trifásico com terra: F+F+F+T;
- interruptor de uma seção: F+R+T;
- interruptor de duas seções: F+R1+R2+T;
- interruptor de três seções: F+R1+R2+R3+T;
- alimentação do primeiro paralelo: F+T;
- ligação entre paralelos e intermediários: V1+V2+T;
- saída do último paralelo para a luminária: R+T;
- distribuição de retorno: acrescenta R ao trecho correspondente.

Quando existe uma caixa de passagem no circuito, o traçado automático liga primeiro o QD às caixas. Cada carga sai da caixa mais próxima e os interruptores também se ligam a uma caixa. Os retornos são distribuídos da caixa somente até as luminárias do grupo correspondente. É possível lançar várias caixas no mesmo circuito, por exemplo uma na cozinha e uma em cada banheiro.

O modo manual continua disponível. Em interruptores de duas ou três seções, informe os grupos separados por vírgula, como S1,S2 ou S1,S2,S3; cada retorno é levado somente às luminárias do grupo correspondente. Dois interruptores paralelos com o mesmo grupo formam um par. Interruptores intermediários do mesmo grupo são ordenados entre eles. A geração avisa quando falta um grupo ou uma luminária correspondente, quando a quantidade de grupos está incorreta ou quando um comando paralelo está incompleto.

## Fiação pelo interior das paredes

Em **Central ElectriCAD → Fiação e eletrodutos → Gerar fiação**, marque **Planejar percurso por paredes e teto**. Selecione **Automático: parede, teto ou misto** para comparar as alternativas, ou **Somente paredes** para manter o comportamento anterior. Escolha a camada das duas faces das paredes e a unidade da planta. Com **Limites automáticos (recomendado)**, não é necessário preencher espessura mínima, máxima nem distância dos pontos ao eixo. Desmarque essa opção para exibir os três ajustes manuais em centímetros.

Os limites automáticos são estimados novamente a partir da camada escolhida, tanto no desenho como nas análises. O programa usa a espessura mediana ponderada pelo comprimento comum de pares de faces quase paralelas, estreitas e compridas. A busca inicial considera separações de 2 a 60 cm e sobreposição de pelo menos 40 cm e três vezes a separação; são heurísticas geométricas, não valores de norma. A faixa resultante vai de um décimo a duas vezes a espessura estimada, com limites internos de 0,5–4 cm para a mínima e 15–60 cm para a máxima. A aproximação dos pontos é três vezes a espessura, limitada a 30–60 cm. Sem evidência suficiente, usa 8–30 cm de espessura e 45 cm de aproximação. Limites finitos evitam usar a largura de um cômodo como parede ou ligar um ponto distante como se estivesse nela.

Novos projetos começam com os limites automáticos. Projetos de versões anteriores conservam as medidas salvas: marque **Limites automáticos** uma vez e gere novamente para adotar a estimativa. As medidas manuais ficam guardadas para quando a opção for desmarcada. Camadas com detalhes ambíguos ou paredes fora da faixa de reconhecimento podem precisar do ajuste manual.

O plugin lê entidades LINE e segmentos retos de polilinhas abertas ou fechadas, reconhece pares de faces quase paralelas e calcula o eixo entre elas. As ligações automáticas entre pontos próximos às paredes acompanham os eixos conectados, inclusive em cantos e paredes inclinadas. Pequenos trechos ligam o centro do símbolo ao eixo da parede. A camada e as medidas ficam salvas no marcador da fiação dentro do DXF e são reaplicadas ao mover ou editar pontos. Desmarcar a opção restaura o traçado por ambientes.

Em **Somente paredes**, as ligações com luminárias de teto também acompanham as paredes. Um ramal perpendicular conecta a luminária a uma parede visível e ligada ao restante do percurso; o ramal não cruza outros eixos de parede reconhecidos. Entre as opções alcançáveis, o plugin escolhe o menor percurso total, incluindo os ramais. A distância máxima até o eixo vale para quadros e pontos de parede, permitindo que as luminárias fiquem no centro do cômodo. Ligações de alimentação e retorno mantêm os circuitos e grupos de comando cadastrados. Desenho e cálculos de comprimento usam o mesmo caminho em planta.

Percursos manuais têm prioridade. Tomadas no piso conservam o traçado habitual; esta versão não deduz subidas, descidas nem a estrutura da laje. Alimentadores entre quadros mantêm o percurso próprio já configurado. Para um trecho específico diferente da sugestão, use **Traçar eletroduto**. Após atualizar de uma versão anterior, gere a fiação novamente com a opção de paredes ativada para substituir o desenho antigo.

Em cantos onde uma face termina um pouco antes da outra, o reconhecimento usa esse prolongamento para unir os eixos, limitado à meia largura da parede. Isso corrige encontros recortados sem ampliar a tolerância de toda a planta nem unir paredes paralelas separadas por vãos.

Em **Somente paredes**, se não houver caminho contínuo ou algum ponto estiver afastado demais do eixo, o trecho permanece esquemático e recebe **REVISAR PAREDES** na planta. Essa ligação pendente não indica uma passagem pelo teto. A distância é medida do ponto cadastrado ao eixo entre as faces: por exemplo, um símbolo a 40 cm do eixo excede o limite de 30 cm, mesmo que pareça perto da parede. Aproxime o ponto ou ajuste o limite conforme a posição desejada dos símbolos. O resumo informa os circuitos afetados. Corrija esses trechos antes de considerar seus comprimentos definitivos. Desenho, lista de materiais e análises recebem os mesmos desvios calculados.

Use uma camada dedicada às paredes: móveis e detalhes paralelos na mesma camada podem ser confundidos com faces. Arcos, hachuras, imagens e paredes dentro de blocos/INSERT não são interpretados. Vãos maiores que a tolerância geométrica não são fechados automaticamente. O limite inicial é de 1200 segmentos de faces e 600 eixos; para plantas maiores, separe a área de trabalho em outra camada. O reconhecimento é uma sugestão geométrica e deve ser conferido na planta.

### Escolha automática entre parede e teto

O modo **Automático: parede, teto ou misto** pode seguir uma parede, subir para atravessar um trecho pelo teto e voltar à parede. Sem paredes reconhecidas ou com a camada vazia, usa o teto. Isso substitui o aviso REVISAR PAREDES por um percurso de teto identificado quando a geometria e as opções são válidas. **Somente paredes** continua sinalizando ligações que não têm caminho contínuo.

O critério **Equilibrado** compara comprimento e mudanças de plano. **Priorizar paredes** aceita desvios maiores para aproveitar paredes; **Menor percurso** favorece atalhos pelo teto. A escolha considera a rede reconhecida, projeções dos pontos e conexões de teto entre seus nós; é uma sugestão geométrica, não uma otimização da execução em 3D. Os escores internos são `Lp + 1,6 × Lt + 2 × trocas`, `Lp + 2,5 × Lt + 3 × trocas` e `Lp + Lt + 0,25 × trocas`, respectivamente, com Lp/Lt em metros. Essas penalidades são preferências de traçado, não alturas nem comprimentos adicionais de cabo.

O desenho usa linha contínua na parede, tracejada no teto e marca **SOBE/DESCE** nas transições. Alimentação, neutro, proteção e retornos permanecem associados ao mesmo circuito e grupo de comando. Desenho, queda de tensão, dimensionamento e materiais usam os mesmos segmentos em planta. Segmentos conhecidos de teto e parede não são agrupados como o mesmo duto; percursos manuais sem plano declarado conservam a hipótese de agrupamento no dimensionamento, mas não reduzem a metragem de um segmento com plano conhecido.

O DXF 2D não revela vigas, altura do teto, lajes, forro, áreas sem cobertura ou viabilidade de passar acima de uma porta. As linhas de teto são sugestões a conferir nesses locais. Os desníveis físicos continuam informados na tabela de materiais; as transições intermediárias não ganham altura automática. Confira essa tabela e os percursos antes de usar os quantitativos como definitivos. É possível substituir qualquer ligação por **Traçar eletroduto**; o percurso manual tem prioridade. Projetos antigos mantêm o modo anterior até você selecionar o automático e gerar a fiação novamente.

## Percursos manuais dos eletrodutos

Use **Elétrica — Traçar eletroduto** depois de gerar a fiação pela primeira vez:

1. Clique próximo ao símbolo de origem ou a um QD.
2. Clique nos cantos e desvios necessários para contornar paredes.
3. Clique próximo ao símbolo de destino para finalizar.

O destino só é aceito quando os dois pontos já formam uma ligação elétrica calculada pelo circuito e pelo grupo de comando. Com mais de um quadro, cada símbolo de QD é uma extremidade própria: o trecho que alimenta um circuito de subquadro começa no símbolo desse subquadro, e clicar em outro quadro não o encontra. O percurso manual substitui o traçado automático desse trecho, mas preserva seus condutores, retornos e viajantes. Repita o comando entre os mesmos pontos para editar o percurso. Clicando em dois símbolos de QD, o percurso é o do alimentador entre eles, quando o quadro alimentado mede o alimentador na planta; o comprimento novo passa a valer nas análises.

Use **Elétrica — Excluir eletroduto** para remover apenas o percurso manual. A lista mostra o circuito, as duas extremidades — no trecho que sai de um quadro, qual quadro — e a quantidade de desvios. O trecho volta imediatamente ao desenho automático. Ao excluir um ponto elétrico, seus percursos manuais também são removidos.

## Legenda elétrica automática

Use **Elétrica — Gerar legenda** e indique o canto superior esquerdo da tabela. O plugin procura as variantes usadas no desenho, remove duplicidades e cria uma linha vetorial para cada tomada, luminária, interruptor, equipamento ou caixa presente.

A posição e a escala da legenda ficam salvas no DXF. Depois de criada, ela é atualizada automaticamente quando pontos são inseridos, editados, copiados, movidos, girados ou excluídos. Para reposicioná-la, execute **Gerar legenda** novamente e indique outro local.

A legenda é desenhada na camada **ELECTRICAD_LEGENDA**, separada dos pontos, da fiação e do quadro.

## Relatório CSV para Excel

Use **Elétrica — Exportar relatório CSV** ou o botão **Exportar relatório** na Central e escolha onde salvar o arquivo. O relatório reúne os dados atuais do DXF nas seções quadros, circuitos, pontos, eletrodutos manuais e verificação do projeto.

O arquivo usa UTF-8 com marca de codificação, ponto e vírgula como separador e vírgula decimal. Assim, acentos, colunas e valores numéricos são reconhecidos pelo Excel configurado para português. A seção de quadros traz uma linha por quadro, com quem o alimenta, as seções e o comprimento do alimentador — o medido na planta, quando o quadro pede. A seção de circuitos inclui o quadro de cada circuito, carga ativa e aparente, corrente calculada, disjuntor, cabo, composição dos condutores e a fase atribuída, distribuída entre os circuitos do mesmo quadro, como no quadro de cargas. A seção final leva para a planilha as mesmas pendências mostradas por **Verificar projeto**.

## Lista automática de materiais

Use **Elétrica — Exportar lista de materiais** ou o botão **Lista de materiais** na Central. Antes de salvar, escolha a unidade usada nas coordenadas da planta — metros, centímetros ou milímetros —, a reserva para cortes e sobras e a tabela de desníveis por ponto.

A tabela de desníveis informa, para cada variante de símbolo, quantos metros de eletroduto descem ou sobem do percurso horizontal até o dispositivo, no formato `variante=metros`. O desnível é contado uma vez por ponto, ainda que ele apareça em mais de uma ligação, e entra tanto no eletroduto quanto nos condutores daquele trecho, com a reserva aplicada sobre o total. Os valores iniciais — tomada média a 1,3 m, interruptor a 1,1 m, luz de teto em zero — supõem tomadas alimentadas pelo piso e iluminação e comandos pelo teto. Variantes ausentes da tabela contam desnível zero.

O CSV conta os pontos por circuito e por variante de símbolo, relaciona os disjuntores dos circuitos e as proteções cadastradas em cada quadro — disjuntor geral, DR e DPS — e separa os comprimentos dos condutores por função: fase, neutro, proteção, retorno e viajante. A seção dos condutores usa a bitola configurada em cada circuito. O alimentador de cada quadro entra com o seu eletroduto, no diâmetro do dimensionamento de eletrodutos, e com os cabos de fase, neutro quando necessário e proteção, pelo comprimento informado ou medido na planta e com a mesma reserva escolhida; sem as seções cadastradas, os condutores do alimentador aparecem como pendência.

Os comprimentos são calculados quando a fiação já foi gerada, sobre as mesmas ligações da planta, com cada circuito saindo do seu quadro. Percursos manuais consideram todos os cantos indicados; os demais usam a distância entre os centros dos pontos conectados ou, quando a reta atravessaria uma reentrância do ambiente, o desvio por dentro do contorno. A reserva escolhida é aplicada aos condutores e eletrodutos. Se a fiação ainda não existir, o arquivo continua trazendo componentes e proteções e informa que os comprimentos estão pendentes.

Os eletrodutos saem por diâmetro, somados no projeto inteiro, com o DN do dimensionamento de eletrodutos calculado com os últimos parâmetros gravados em **Dimensionar eletrodutos**. O trecho que vários circuitos dividem entra uma vez só, com o maior diâmetro entre os que passam por ele, pelo mesmo critério e pela mesma tolerância do dimensionamento. Os condutores continuam contados por circuito em todo o percurso, porque cada circuito tem os seus. Se as tabelas de diâmetros não puderem ser lidas, o eletroduto aparece com o diâmetro a definir, e o aviso ao final da exportação diz isso.

## Análise de queda de tensão

Gere a fiação e use **Elétrica — Analisar queda de tensão** ou o botão **Queda de tensão** na Central. Informe a unidade das coordenadas, a resistividade, a reatância dos condutores e o limite percentual que deseja comparar. O resultado identifica o quadro de cada circuito e separa a queda do circuito, a parcela dos alimentadores e o total acumulado. Também apresenta o percurso até a carga mais desfavorável, corrente calculada, seção cadastrada, tensão estimada na carga, seção mínima matemática e situação.

A análise segue a árvore principal do circuito, a partir do quadro a que ele pertence, e considera os desvios dos percursos manuais e os do traçado automático por dentro dos ambientes. Retornos e viajantes não são usados como atalhos na busca. Circuitos sem configuração, seção, carga ou percurso aparecem como pendentes na tabela. O botão **Exportar CSV** salva os mesmos resultados para conferência no Excel.
O cálculo usa o momento de corrente: `M = Σ(I_trecho × L_trecho)`, somando trecho a trecho do caminho a corrente que de fato passa por ele. A queda é `ΔU = k × M × (ρ × cosφ / S + X × senφ)`, com `k = 2` para uma ou duas fases e `k = √3` para trifásico equilibrado. As formas com fator 2 e √3 seguem as fórmulas de regime permanente do [Electrical Installation Guide da Schneider Electric](https://www.electrical-installation.org/enwiki/Calculation_of_voltage_drop_in_steady_load_conditions). O valor inicial de `ρ = 0,0237 Ω·mm²/m` também vem do caso de cobre apresentado nesse guia; o campo é editável. Como referência física, o [NIST registra 0,017241 Ω·mm²/m](https://nvlpubs.nist.gov/nistpubs/Legacy/circ/nbscircular73e2.pdf) para cobre recozido a 20 °C. A reatância inicial de `X = 0,0001 Ω/m` é um valor típico de cabo em eletroduto e também é editável.

A carga mais desfavorável é a de maior momento, que nem sempre é a mais distante: um ramal curto com muita carga a montante pode superar um ramal longo pouco carregado. **Os valores calculados são menores que os das versões anteriores**, que levavam a corrente total do circuito por todo o percurso; a hipótese antiga era conservadora, e a atual descreve melhor a instalação. Revise os circuitos que estavam próximos do limite.

A queda do alimentador entra em todos os circuitos. Como os dois trechos estão em tensões diferentes — o alimentador na tensão do quadro, o circuito na sua própria — as parcelas são somadas em percentual, cada uma referida à tensão nominal do seu trecho, e o limite passa a valer para a queda acumulada desde a origem. Isso reduz o que sobra para o circuito: a seção mínima sugerida mira o limite menos a parcela do alimentador. Quando o alimentador sozinho já estoura o limite, a situação registra isso e nenhuma seção é sugerida.

A parcela reativa não depende da seção do cabo. Quando ela sozinha excede o que restou, a situação registra que aumentar a bitola não resolve e a seção mínima não é sugerida.
O cálculo implementa uma aproximação resistiva: `ΔU = 2 × ρ × L × I × cosφ / S` para uma ou duas fases e `ΔU = √3 × ρ × L × I × cosφ / S` para trifásico equilibrado. As formas com fator 2 e √3 seguem as fórmulas de regime permanente do [Electrical Installation Guide da Schneider Electric](https://www.electrical-installation.org/enwiki/Calculation_of_voltage_drop_in_steady_load_conditions). O valor inicial de `ρ = 0,0237 Ω·mm²/m` também vem do caso de cobre apresentado nesse guia; o campo é editável. Como referência física, o [NIST registra 0,017241 Ω·mm²/m](https://nvlpubs.nist.gov/nistpubs/Legacy/circ/nbscircular73e2.pdf) para cobre recozido a 20 °C.

O limite percentual é apenas um parâmetro configurável de comparação. A seção mínima mostrada é o resultado matemático direto e não é arredondada para uma bitola comercial.

## Dimensionamento assistido dos circuitos

Use **Elétrica — Dimensionar circuitos** ou o botão correspondente na Central. A função calcula a corrente de cada circuito e procura uma combinação de seção e disjuntor que satisfaça `Ib ≤ In ≤ Iz corrigida`. Quando a fiação existe, a seção escolhida também deve ser igual ou superior à mínima calculada para o limite de queda informado.

A janela permite configurar:

- unidade das coordenadas da planta, resistividade e limite de queda de tensão;
- fator de correção geral da capacidade, usado como reserva para condições não cobertas pelas tabelas;
- temperatura ambiente e as tabelas de fator por temperatura e por agrupamento;
- se o agrupamento deve ser contado pelos eletrodutos da planta;
- margem adicional sobre a corrente calculada;
- seções mínimas para circuitos somente de iluminação e para os demais circuitos;
- tabela `seção=capacidade` dos cabos e lista de correntes nominais dos disjuntores disponíveis.

### Fator de correção automático

O fator aplicado a cada circuito é o produto de dois termos: temperatura e agrupamento. A temperatura usa a menor faixa cadastrada que ainda cubra o valor informado — 38 °C cai na faixa de 40 e não na de 35, porque arredondar para baixo superestimaria a capacidade do cabo. O agrupamento usa a maior quantidade cadastrada que não ultrapasse a real, e a última linha vale para tudo acima dela.

Com a fiação gerada e a opção marcada, a quantidade de circuitos agrupados vem da planta: é o maior número de circuitos distintos que dividem um mesmo trecho do percurso, pelo mesmo critério geométrico do dimensionamento de eletrodutos. Sem fiação, ou com a opção desmarcada, todo circuito conta como isolado e vale apenas o fator de temperatura. O fator geral da janela continua valendo para os circuitos que não aparecem na contagem.

As tabelas iniciais — `30=1;35=0,94;40=0,87;...` e `1=1;2=0,8;3=0,7;...` — são valores de partida para cabo de PVC em eletroduto. **Confira-as contra a norma e o método de instalação do seu projeto**: o plugin não deduz isolação nem método, e uma tabela errada aqui propaga para a seção sugerida de todos os circuitos.

A tabela inicial de capacidade usa o método B1 para condutores de cobre com isolação de 70 °C, dois condutores carregados e temperatura ambiente de 30 °C. Os valores iniciais — por exemplo, 17,5 A para 1,5 mm², 24 A para 2,5 mm² e 32 A para 4 mm² — são publicados na tabela de capacidade da família [Nexans LSHF/A 450/750 V](https://www.nexans.com.br/pt/products/Construction/Insulated-copper-cables-for-low-voltage/Low.smoke.and.free.halogen.cables/Nexans-LSH37551.html). Para outro método, quantidade de condutores carregados, isolação ou fabricante, substitua a tabela e informe os fatores correspondentes.

O resultado compara o cabo e o disjuntor cadastrados com os valores sugeridos, apresenta a capacidade corrigida, o maior percurso, as seções mínimas e a queda prevista. **Exportar CSV** cria uma memória de cálculo. **Aplicar sugestões** grava no DXF a seção e o disjuntor recomendados para todos os circuitos calculáveis e atualiza automaticamente a fiação e o quadro.

Se a fiação ainda não tiver sido gerada, a sugestão considera corrente, capacidade e seção mínima, mas informa que a verificação de queda está sem percurso. A aplicação continua sendo assistida: método de instalação, fatores, proteção contra curto-circuito e coordenação devem ser conferidos pelo responsável técnico.

## Demanda e simultaneidade do quadro

Use **Elétrica — Calcular demanda do quadro** ou o botão **Demanda do quadro** na Central. A janela permite informar fatores independentes para iluminação, tomadas de uso geral, chuveiros e aquecimento, ar-condicionado, motores e outros equipamentos/TUE. Todos começam em 100%, de modo que a primeira análise usa a carga instalada integral.

Para cada ponto, cargas cadastradas em VA são usadas diretamente. Cargas em W são convertidas pela relação S = P / (FP × η) do circuito. O plugin soma a carga instalada e a demanda de cada circuito, redistribui os circuitos entre as fases com base na carga demandada e apresenta:

- carga instalada e demanda calculada em VA;
- fator resultante de cada circuito;
- fase ou fases atribuídas;
- corrente demandada do circuito e corrente acumulada em cada fase;
- maior corrente de fase, corrente com a margem configurada e disjuntor geral sugerido.

Para circuitos de uma ou duas fases, a corrente é calculada por I = S / V. Para circuitos trifásicos, usa I = S / (√3 × V). O disjuntor sugerido é o primeiro valor da lista editável que não fica abaixo da maior corrente de fase com a margem informada.

**Aplicar disjuntor geral** grava a sugestão na configuração do quadro e atualiza o diagrama existente. **Exportar CSV** cria uma memória com os parâmetros, totais, correntes por fase e resultados de todos os circuitos.

Os percentuais são dados de entrada do projeto. O plugin não fixa automaticamente uma tabela normativa porque os critérios dependem da instalação e da concessionária. Como exemplo dessa variação, a [norma de fornecimento em tensão secundária da Neoenergia](https://www.neoenergia.com/documents/d/bahia/dis-nor-030-fornecimento-de-energia-eletrica-em-tensao-secundaria-de-distribuicao-a-edificacoes-individuais-rev-05-1-pdf?download=true) publica critérios e tabelas próprios para suas categorias de atendimento. Confirme os valores aplicáveis antes de gravar a sugestão.

A comparação confirma somente que a corrente nominal do disjuntor geral não é inferior à demanda informada. Para dimensionar os condutores da entrada, use **Dimensionar alimentador**; para a categoria de atendimento e o padrão da concessionária, **Entrada de serviço**. A proteção contra curto-circuito, a seletividade, o DR e o DPS ainda precisam ser verificados pelo responsável técnico.

## Dimensionamento do alimentador

Use **Elétrica — Dimensionar alimentador** depois de configurar o quadro. A função reaproveita o cálculo de demanda: a primeira janela pede os fatores por categoria e a margem do disjuntor geral; a segunda pede os parâmetros do alimentador — comprimento do trecho, resistividade, limite de queda, fator de correção de capacidade, seção mínima de fase e a tabela de capacidade dos cabos.

O resultado compara a configuração atual do quadro com a sugerida e apresenta:

- carga instalada, demanda calculada e corrente requerida com margem;
- disjuntor geral sugerido;
- seções de fase, neutro e condutor de proteção;
- capacidade corrigida e queda de tensão da solução escolhida.

A seção adotada é a maior entre a mínima de uso informada e a mínima exigida pelo limite de queda, e o cabo escolhido precisa ter capacidade corrigida igual ou superior ao disjuntor sugerido. O neutro só é dimensionado quando a alimentação do quadro o exige; o condutor de proteção acompanha a seção de fase quando está habilitado.

**Aplicar ao quadro** grava disjuntor geral, seções e comprimento na configuração e atualiza o diagrama existente. O alimentador também aparece na Central, no diagrama unifilar, no relatório geral e na lista de materiais. **Exportar CSV** gera a memória de cálculo com todos os parâmetros usados.

## Entrada de serviço

Use **Elétrica — Dimensionar entrada de serviço** ou o botão **Entrada de serviço** na página **Dimensionamento** da Central. A primeira janela é a da demanda, com os fatores e a margem; a segunda pede a concessionária e a tabela de categorias da norma de fornecimento dela, uma categoria por linha:

```
# categoria; fases; limite; disjuntor (A); cabo (mm²); eletroduto (DN)
M1; 1; 5 kVA; 40; 10; 25
T1; 3; 23 kVA; 63; 16; 32
```

O limite em **kVA** compara com a demanda; em **kW**, com a carga instalada, que soma a potência ativa dos pontos — o que foi lançado em VA entra pelo fator de potência do circuito. Sem unidade, vale kVA, e uma mesma tabela pode misturar os dois critérios. Cabo e eletroduto podem ficar em branco, e as linhas começando por `#` são comentários, bons para anotar a norma e a revisão de onde a tabela saiu. A janela só aceita a tabela quando todas as linhas podem ser lidas e mostra a primeira que não pôde. O nome da concessionária é o mesmo do memorial: preenchido num, aparece no outro.

**A tabela que vem com o plugin é só um exemplo**, sem valor normativo. Enquanto ela tiver a linha `# EXEMPLO`, a janela, o resultado e o memorial avisam que a categoria precisa ser conferida. Troque pela tabela da sua concessionária — categorias, limites e padrões mudam de uma para outra — e apague essa linha.

A categoria é a primeira da tabela, de cima para baixo, com as fases do quadro de origem e um limite que comporta a carga. A demanda é a dos quadros de origem, já com a dos subquadros, e a corrente sai dela na tensão e nas fases desse quadro. Quando nenhuma categoria com essas fases comporta a carga, o resultado aponta a primeira com mais fases que comporta; acima de todas, pede que o atendimento seja definido com a concessionária. Circuitos com carga ainda sem configuração deixam a demanda incompleta, e isso vira pendência.

O disjuntor do padrão protege o alimentador do quadro de origem, por isso o resultado confere, em cada quadro ligado à entrada:

- se o disjuntor geral do quadro não passa do disjuntor da entrada;
- se a capacidade do alimentador, pela tabela e pelo fator de correção gravados em **Dimensionar alimentador**, não fica abaixo do disjuntor da entrada — e, quando fica, qual a menor seção da tabela que ele protege.

Disjuntor geral ou seção do alimentador ainda não informados ficam como não verificados, sem pendência nova, porque a demanda e o alimentador já os apontam. **Exportar CSV** gera a memória com a carga, a demanda, a categoria, a coordenação com os quadros e a tabela usada. O memorial descreve a entrada na seção de fornecimento e leva para as pendências a tabela de exemplo, a categoria não encontrada e os problemas de coordenação.

## Dimensionamento dos eletrodutos

Depois de gerar a fiação, use **Elétrica — Dimensionar eletrodutos** ou o botão correspondente na Central:

1. Confirme a unidade usada nas coordenadas da planta.
2. Informe o limite de ocupação que deseja comparar.
3. Informe a tolerância de percurso compartilhado.
4. Confira a tabela `seção=diâmetro externo` dos cabos.
5. Confira a tabela `DN=diâmetro interno` dos eletrodutos.
6. Clique em **Calcular** e, se desejar, exporte o resultado para CSV.

Cada ligação é analisada com os condutores que realmente aparecem naquele trecho, incluindo fases, neutro, proteção, retornos e viajantes. O resultado mostra quantidade e composição dos condutores, seção, diâmetro externo do cabo, área ocupada, DI mínimo calculado, DN sugerido, ocupação percentual e comprimento. O CSV também resume o comprimento calculado para cada DN aprovado.

A área ocupada é a soma das áreas circulares externas dos condutores: `A = Σ(n × π × d² / 4)`. O diâmetro interno mínimo é obtido por `DI = √(4 × A / (π × limite))`. O plugin escolhe o menor eletroduto cadastrado cuja ocupação não ultrapasse o limite informado.

A tabela inicial de cabos usa os diâmetros externos publicados para a família [Nexans LSHF/A 450/750 V](https://www.nexans.com.br/pt/products/Construction/Insulated-copper-cables-for-low-voltage/Low.smoke.and.free.halogen.cables/Nexans-LSH37551.html). A tabela inicial de eletrodutos usa DN20, DN25 e DN32 com diâmetros internos de 15,8 mm, 19,4 mm e 25,6 mm, respectivamente, conforme a [ficha técnica do eletroduto flexível corrugado leve da Krona](https://www.krona.com.br/wp-content/uploads/2016/03/PE001080-Ficha-Tecnica-Eletroduto-Flexivel-Corrugado-Leve.pdf). Esses valores são referências de produtos específicos e podem ser substituídos na própria janela.

O limite inicial de 40% é um parâmetro do programa e permanece editável.

### Eletrodutos compartilhados

Ligações cujos percursos coincidem na planta são dimensionadas como um único eletroduto. O plugin compara os trechos de cada ligação e considera que dois deles dividem o mesmo duto quando estão a menos de 5° de paralelismo, dentro da tolerância informada e com sobreposição ao longo do percurso maior que essa tolerância. Encostar apenas em um vértice comum — como vários circuitos partindo do QD — não caracteriza compartilhamento.

O alimentador de cada quadro também entra na tabela, como `ALIM. QD2`, do quadro que o alimenta — ou da entrada, no principal — até ele. Cada condutor conta com a seção cadastrada para a sua função — fases, neutro quando exigido e PE — e o alimentador corre em duto próprio, sem dividir trecho com os circuitos. Sem as seções do alimentador cadastradas no quadro, a linha fica pendente.

Para cada ligação, o dimensionamento usa o trecho mais carregado do seu percurso: a área do feixe soma os condutores de todas as ligações que dividem aquele trecho. As colunas **Compartilha com**, **Área do feixe** e **Qtd. no feixe** mostram quais circuitos e quantos condutores entraram na conta, e a situação registra a combinação adotada. No resumo por diâmetro do CSV, o trecho dividido entra uma vez só, com o maior diâmetro entre as ligações que passam por ele, como na lista de materiais.

A tolerância inicial é de 10 cm, compatível com percursos desenhados manualmente ao longo de uma mesma parede. Informar zero desliga o agrupamento e volta ao comportamento anterior, em que cada ligação é um duto próprio.

## Análise de curto-circuito

Use **Elétrica — Analisar curto-circuito** ou o botão correspondente na Central. A janela pede a corrente de curto presumida na origem do quadro — o dado que a concessionária publica para o ponto de entrega —, a capacidade de interrupção dos disjuntores empregados, o múltiplo de atuação magnética da curva adotada (5 para B, 10 para C, 20 para D), os fatores de tensão e o multiplicador de resistividade a quente.

O método é o das impedâncias acumuladas. A impedância por condutor de um trecho é `z = L × √((ρ/S)² + X²)`, e a corrente num ponto é `Icc = c × U / (k × z_acumulado)`, com `k = 2` para uma ou duas fases e `k = √3` para trifásico — a mesma convenção do cálculo de queda de tensão, para que as duas análises contem a mesma história sobre o mesmo circuito. A impedância equivalente da origem é deduzida da corrente presumida informada.

Dois valores são apresentados por circuito, porque servem a verificações opostas:

- **Icc máximo**, na falta junto ao disjuntor, ainda sem o cabo do ramal. É o que a capacidade de interrupção precisa suportar;
- **Icc mínimo**, na falta junto à carga mais distante e com o condutor quente. É o que precisa bastar para o disjuntor atuar por curto. Um percurso longo com seção pequena derruba esse valor e o disjuntor pode não desarmar.

O comprimento de cada circuito é o mesmo maior percurso usado no dimensionamento assistido, e não uma segunda medida.

**O que o método não cobre:** contribuição de motores, assimetria inicial, impedância de arco e a verificação térmica do condutor (I²t). São simplificações deliberadas de um método de instalação predial. **Confirme os resultados antes de especificar as proteções** — um Icc subestimado leva a disjuntor com capacidade de interrupção insuficiente, e a falha aparece justamente no curto.

### Solicitação térmica do condutor

Saber a corrente de curto não basta: o condutor precisa suportar a energia passante até a proteção abrir. A verificação usa `S ≥ Icc × √t / k`, com o Icc máximo do circuito — o de maior energia —, o tempo de eliminação da falta informado e a constante `k` do condutor: 115 para cobre com PVC, 143 para cobre com EPR ou XLPE, 76 e 94 para os equivalentes em alumínio.

Ao lado da seção mínima exigida, o resultado mostra **quanto tempo a seção instalada suporta**, por `t = (k × S / Icc)²`. Esse é o número a comparar com a curva da proteção: se o cabo aguenta 20 ms e o disjuntor abre em 10 ms, a coordenação existe; se aguenta 5 ms, não.

O alimentador passa pela mesma conta, com o Icc calculado no quadro.

**O tempo de eliminação é um dado seu, não da curva real.** O plugin não conhece a característica tempo-corrente do disjuntor especificado; ele aplica o tempo que você informar. Um tempo otimista aqui produz uma aprovação falsa.

### Seletividade com o disjuntor geral

A mesma análise verifica se uma falta no ramal derruba só o seu disjuntor ou leva junto o geral. São duas condições, e as duas precisam valer:

- **relação entre nominais** — a corrente do geral precisa ser pelo menos a relação informada vezes a do ramal. O padrão é 1,6;
- **limite de seletividade** — o Icc máximo do circuito precisa ficar abaixo de `In_geral × múltiplo do geral`, que é a corrente em que o geral passa a atuar por curto. Acima desse limite os dois desarmam, e um defeito local apaga o quadro inteiro.

O limite aparece por circuito, em kA, junto do Icc que ele veria. Isso torna visível o caso incômodo: a proteção pode ser seletiva num circuito distante, onde o Icc já caiu, e deixar de ser num circuito curto perto do quadro.

**A verificação é apenas amperimétrica.** Ela não considera a sobreposição das curvas tempo-corrente nem as tabelas de seletividade do fabricante, que são o critério definitivo para pares de disjuntores reais. Use o resultado para achar os casos claramente não seletivos, não para declarar seletividade garantida.

## Verificação de DR e DPS

Use **Elétrica — Verificar DR e DPS** ou o botão correspondente na Central. A janela permite informar as categorias de ambiente que exigem proteção diferencial, os equipamentos que a exigem onde quer que estejam, a sensibilidade máxima aceita e como a instalação é alimentada.

Cada circuito é marcado como exigindo DR quando algum de seus pontos está em ambiente de categoria listada — banheiro, cozinha e área de serviço, varanda — ou é um equipamento da lista, como o chuveiro. Quando o cômodo ainda não foi classificado, o plugin tenta deduzir a categoria pelo nome. O resultado mostra o motivo de cada exigência, e não apenas o veredito.

A verificação confronta essas exigências com o quadro: se há DR, se a sensibilidade cadastrada serve para proteção de pessoas e se a corrente nominal do DR cobre a soma das correntes dos circuitos que ele precisa proteger. Para o DPS, compara a presença com o que a alimentação informada exige.

**O que esta função não faz:** dimensionar os dispositivos. A classe do DPS, sua corrente de descarga e o nível de proteção dependem do nível ceráunico e da suportabilidade dos equipamentos; o tipo do DR depende da natureza das cargas. Nada disso está no desenho, e o plugin não inventa esses valores — ele verifica cobertura e coerência, que é o que os dados permitem.

## Prancha e carimbo

Use **Elétrica — Inserir prancha e carimbo** ou o botão correspondente na Central. Escolha o formato, a orientação, a escala e a unidade em que a planta foi desenhada; preencha os campos do carimbo; e indique o canto inferior esquerdo da folha.

Os formatos e as margens seguem a série A da [ABNT NBR 10068](https://www.abntcatalogo.com.br/norma.aspx?ID=4084): margem esquerda de 25 mm para encadernação e 10 mm nos demais lados, exceto no A4, cuja margem menor é de 7 mm. O carimbo fica no canto inferior direito do quadro, com 175 mm de largura, reduzido quando a área útil do formato não o comporta.

A folha é desenhada em unidades do desenho, não em milímetros de papel. Um milímetro de papel vale `escala ÷ 1000 ÷ unidade da planta` unidades: um A1 em 1:50 com a planta em metros ocupa 42,05 × 29,70 unidades. É por isso que a escala e a unidade precisam estar corretas — errar uma delas produz uma folha com o tamanho errado, sem nenhum aviso.

O desenho fica na camada `ELECTRICAD_PRANCHA` e é regenerado a cada inserção, de modo que trocar de formato ou de escala não deixa a folha anterior para trás.

**O plugin não move nem redimensiona o que já está desenhado.** Ele insere a folha onde você indicar; encaixar a planta dentro do quadro é seu. E o carimbo é preenchido com o que você informar: o plugin não confere registro profissional nem assina o desenho.

## Memorial descritivo

Use **Memorial descritivo** na página **Documentação** da Central. A janela pede os dados da obra — obra, proprietário, endereço, responsável técnico, registro profissional e data — e as especificações que o desenho não guarda: concessionária, esquema de aterramento, condutores e eletrodutos. Obra, proprietário, responsável e registro vêm do carimbo da prancha quando ele está preenchido; os demais campos lembram o que foi usado da última vez.

O documento reúne o que está gravado no desenho e o resultado das análises, em dezoito seções: identificação, objetivo, normas, descrição geral, fornecimento e aterramento com a entrada de serviço, previsão de cargas por ambiente, quadros e demanda, quadro de cargas de cada quadro com a distribuição das fases, dimensionamento dos condutores e das proteções, queda de tensão, alimentadores, DR e DPS, curto-circuito e seletividade, condutores, eletrodutos, relação de materiais, pendências e responsabilidade técnica.

**Os cálculos usam os últimos parâmetros informados em cada análise.** O memorial não pergunta de novo a temperatura ambiente, os fatores de demanda ou o Icc da origem: usa os valores que você confirmou ao rodar cada análise. Para mudar um critério, rode a análise correspondente antes de gerar o memorial. Uma análise cuja tabela não pode ser lida fica de fora e aparece nas pendências.

**Nada é presumido.** O que o projeto ainda não define aparece como pendência, e não como um valor inventado: sem a fiação na planta, a queda de tensão e os eletrodutos dizem que dependem dela; sem quadro configurado, o curto-circuito e o DR dizem que não puderam ser verificados. A seção de pendências junta o que as verificações apontaram — erros e atenções da verificação do projeto, ambientes abaixo dos mínimos, circuitos que não atendem ao dimensionamento, quedas acima do limite, circuitos sem DR, problemas de curto-circuito — e escreve numa linha só a mesma mensagem repetida em vários circuitos.

O arquivo pode ser salvo em **ODT**, que abre no LibreOffice Writer e no Word, ou em **HTML**, para o navegador. O ODT sai em folha A4, com a largura das colunas ajustada a cada tabela, o cabeçalho das tabelas repetido no alto das páginas e a numeração no rodapé. É o formato para revisar e completar o texto antes de assinar: o texto descritivo é um ponto de partida, e as especificações e as conclusões precisam ser conferidas por quem assina.

## Verificação do projeto

Use **Elétrica — Verificar projeto** ou o botão **Verificar projeto** na Central antes de gerar a entrega. A tela separa erros, atenções e informações e indica o circuito ou grupo que precisa de ajuste.

A verificação identifica:

- pontos em circuitos ainda não configurados;
- tensão, fases, disjuntor ou seção de cabo sem definição válida;
- quadro, disjuntor geral e valores do DR pendentes;
- tomadas, luminárias e equipamentos sem potência;
- interruptores sem o número correto de grupos;
- grupos com interruptor sem luminária ou luminária sem interruptor;
- pares de interruptores paralelos incompletos;
- mistura de comandos simples com paralelos no mesmo grupo;
- eletrodutos manuais que não correspondem mais a uma ligação calculada;
- circuitos diferentes que aparecem iguais na planta, como `1` e `C1`;
- circuitos sem caixas de passagem e circuitos configurados sem cargas.

A análise verifica o cadastro e as associações usadas pelo plugin. Ela não executa dimensionamento normativo nem substitui a revisão do profissional responsável.

## Hierarquia de quadros

Cada quadro declara quem o alimenta. O campo vazio significa alimentado pela origem da instalação — a entrada da concessionária —, e é assim que o quadro principal se identifica. Um QGBT na entrada, um QD por pavimento pendurado nele e um quadro de bombas pendurado num QD formam uma árvore com uma raiz só.

Em **Elétrica — Configurar quadro**, o campo do identificador é uma lista: escolha um quadro existente para editá-lo ou digite um identificador novo para criar outro. O campo **Alimentado por** oferece a origem da instalação e os demais quadros do projeto; o próprio quadro nunca aparece na própria lista. Ao salvar, a hierarquia é validada e os problemas encontrados aparecem no aviso de confirmação, em vez de só surgirem depois numa análise.

Os circuitos declaram a que quadro pertencem. Circuito sem quadro declarado fica no principal, de modo que projetos feitos antes desta versão continuam válidos sem edição.

A validação aponta o que quebra a árvore: identificador repetido, quadro alimentado por outro que não existe, quadro alimentando a si mesmo, ciclo que nunca chega à origem, nenhuma raiz, ou mais de uma raiz — cada instalação tem uma entrada.

A queda de tensão usa a cadeia própria de cada circuito: a parcela a montante soma os alimentadores entre o quadro do circuito e a origem. Em cada trecho entra a carga dos circuitos ligados naquele quadro e nos quadros a jusante. Assim, um circuito do QGBT não recebe a queda do alimentador de um subquadro, enquanto um circuito no terceiro nível acumula os três trechos.

A análise de curto-circuito também percorre a hierarquia: a impedância acumula a cada trecho de alimentador, de modo que um quadro no terceiro nível vê menos corrente de curto que a entrada, e cada circuito herda o Icc do seu próprio quadro. A seletividade compara o ramal com o disjuntor geral do quadro a que ele pertence, e não com o da entrada. O resultado traz uma linha por quadro, com o Icc, o comprimento acumulado a montante e a verificação térmica do alimentador.

A verificação de DR e DPS também é por quadro: cada circuito é confrontado com o DR do quadro a que pertence, e o resultado traz uma linha por quadro com quantos circuitos ele precisa proteger, a corrente somada e a situação do seu DR e DPS. Um circuito de banheiro pendurado num quadro sem DR aparece descoberto ainda que outro quadro do projeto tenha DR.

A demanda é calculada por quadro e acumulada para cima: cada quadro soma a própria carga demandada com a dos quadros que alimenta, e o disjuntor geral é conferido contra esse total. Um QGBT cuja carga própria caberia num disjuntor pequeno pode ser reprovado pela soma dos subquadros, que é o resultado correto. A corrente vem da potência total demandada, `S / V` para uma ou duas fases e `S / (√3 × V)` para trifásico; o acúmulo não redistribui fases entre quadros, porque a divisão de um quadro não determina a do outro.

O dimensionamento do alimentador acompanha: cada quadro tem o seu, dimensionado para a demanda total dele — a própria mais a dos subquadros — e com o comprimento declarado no próprio quadro. O alimentador de um QGBT pede seção maior que o do subquadro porque carrega os dois.

**As cinco análises percorrem a hierarquia.** O desenho acompanha em parte: **Gerar quadro e diagrama unifilar** pergunta qual quadro posicionar quando há mais de um, e cada quadro é desenhado na sua própria posição com apenas os seus circuitos na tabela de cargas. Como a camada do quadro é limpa de uma vez, todos os quadros já posicionados são redesenhados a cada geração, de modo que posicionar o segundo não apaga o primeiro.

A fiação na planta também: cada quadro guarda a sua posição no desenho, **Gerar fiação na planta** pede uma posição por quadro quando há mais de um, e cada circuito é traçado até o quadro a que pertence. O símbolo do QD é desenhado uma vez por quadro posicionado.

As análises medem essas mesmas ligações. Queda de tensão, dimensionamento dos circuitos, eletrodutos, curto-circuito, lista de materiais e memorial partem de cada circuito no seu quadro, aplicam os percursos manuais e contam o desvio automático por dentro dos ambientes, exatamente como a fiação é montada para o desenho; **Traçar eletroduto** e **Verificar projeto** reconhecem as mesmas ligações. Nas versões anteriores as análises mediam todos os circuitos a partir de um quadro só, o primeiro posicionado, e ignoravam os contornos; um circuito de subquadro saía com um comprimento que não era o traçado. **Refaça as análises dos projetos com subquadros.**

O alimentador entre dois quadros também pode vir da planta. Em **Configurar quadro**, no quadro alimentado, escolha em **Comprimento** que ele seja medido na planta e em qual unidade o desenho está. Com os dois quadros posicionados, a fiação desenha o alimentador do símbolo do quadro que alimenta até o do alimentado, em linha reta, e **Traçar eletroduto** entre os dois símbolos grava o percurso real. O comprimento medido substitui o informado em tudo o que usa o alimentador: queda de tensão acumulada, curto-circuito, quadros e alimentadores do memorial e diagrama unifilar. A planta dá só o percurso horizontal; o que o alimentador sobe e desce entre os quadros entra em **Subidas e descidas**, no mesmo quadro, e é somado à medida. Mantenha o comprimento informado quando os quadros estão em plantas de pavimentos diferentes, porque aí a distância no desenho não é o alimentador, e no quadro alimentado pela entrada da concessionária, que não está na planta.

Com isso a hierarquia percorre o plugin inteiro: modelo, as cinco análises e o desenho.

## Quadro de distribuição

Em **Elétrica — Configurar quadro**, informe:

- identificador e descrição;
- tensão e quantidade de fases;
- neutro e condutor de proteção;
- seções e comprimento do alimentador, este informado ou medido na planta com as subidas e descidas;
- disjuntor geral;
- presença e valores do DR;
- presença do DPS.

A alimentação bifásica pode ou não ter neutro, e a escolha é sua. Num sistema 127/220 V, inclua o neutro quando houver circuitos monofásicos fase-neutro; a entrada fica **F+F+N+T** com o PE habilitado. Sem circuitos de 127 V, deixe o neutro de fora e a entrada fica **F+F+T**. A verificação do projeto aponta como erro o circuito que exige neutro num quadro cujo alimentador não o tem.

## Fiação na planta e diagrama unifilar

As duas saídas têm funções diferentes:

- **Elétrica — Gerar fiação na planta** desenha o QD, os caminhos entre os pontos e identifica fase, neutro, terra, retornos e viajantes.
- **Elétrica — Gerar quadro e diagrama unifilar** desenha a alimentação, disjuntor geral, DR, DPS, barramentos, ramais dos circuitos e o quadro de cargas.

Na fiação, cada trecho automático sai em curva. Quando a reta atravessaria uma reentrância do ambiente, o trecho é desenhado em linha reta pelos cantos internos, como um percurso manual — e é esse caminho que as análises medem.

O quadro de cargas mostra circuito, descrição, fase atribuída, VA, tensão, corrente calculada, disjuntor, cabo e condutores. O balanceamento distribui primeiro as maiores cargas e atribui circuitos monofásicos à fase menos carregada. Circuitos bifásicos e trifásicos dividem a carga entre as fases usadas.

## Instalação

1. Feche o LibreCAD.
2. Copie `electricad1.dll` para `Documentos\LibreCAD\plugins`.
3. Abra novamente o LibreCAD.
4. Abra **Elétrica — Central ElectriCAD** no menu **Plugins**; todos os comandos ficam nela.

O script `install-plugin.ps1` instala a DLL e guarda versões anteriores na subpasta `_backup`.

## Uso sugerido

1. Abra a planta DXF no LibreCAD.
2. Abra **Elétrica — Central ElectriCAD**.
3. Configure o quadro ou a hierarquia de quadros e escolha o tipo de alimentação.
4. Insira tomadas, luminárias, interruptores, equipamentos e, quando necessário, caixas de passagem. Você pode usar um circuito provisório durante o lançamento.
5. Execute **Criar contorno de ambiente** nos cômodos que ainda não possuam uma polilinha fechada adequada. Use **Excluir contorno de ambiente** para corrigir um limite criado incorretamente.
6. Execute **Atribuir ambientes por contorno**, escolha a camada, revise a prévia e aplique as associações corretas.
7. Use **Detectar ambientes** para os pontos sem contorno e **Atribuir ambiente** para as correções manuais.
8. Execute **Medir ambientes**, escolha a unidade e a camada dos contornos, revise as áreas e os perímetros e aplique os resultados corretos.
9. Execute **Gerar etiquetas de ambientes** para mostrar as áreas e, opcionalmente, os perímetros junto aos nomes dos cômodos.
10. Execute **Verificar ambientes**, confira as dimensões e corrija os pontos mínimos indicados.
11. Execute **Sugerir circuitos**, ajuste os limites e a tensão, revise as tabelas e aplique as sugestões.
12. Execute **Verificar projeto** e corrija os erros de associação apresentados.
13. Use **Atribuir circuito** se quiser fazer correções manuais após o planejamento.
14. Use **Copiar ponto**, **Mover ponto** e **Girar ponto** para ajustar os lançamentos. Para três ambientes no mesmo circuito, use grupos distintos, como S1, S2 e S3, repetindo na luminária e no interruptor correspondente.
15. Gere a fiação e indique a posição de cada quadro na planta.
16. Execute **Dimensionar circuitos**, confira os parâmetros e aplique as sugestões de cabo e disjuntor.
17. Execute **Dimensionar eletrodutos**, confirme os diâmetros do fabricante e revise os trechos pendentes.
18. Execute **Demanda do quadro**, informe os fatores adotados e revise cada quadro da hierarquia.
19. Execute **Dimensionar alimentador**, informe o comprimento de cada entrada e revise as seções.
20. Execute **Entrada de serviço** com a tabela de categorias da concessionária e confira a categoria e a proteção do alimentador pelo disjuntor do padrão.
21. Use **Traçar eletroduto** nos trechos que precisam seguir um percurso definido.
22. Execute **Queda de tensão** e confira a soma dos circuitos com seus alimentadores.
23. Execute **Verificar DR e DPS** para conferir cobertura e coerência das proteções de cada quadro.
24. Execute **Analisar curto-circuito** para revisar interrupção, atuação, solicitação térmica e seletividade.
25. Gere o quadro de cargas e o diagrama unifilar em uma área livre do desenho.
26. Use **Gerar legenda** e indique onde a tabela de símbolos deve ficar.
27. Use **Inserir prancha e carimbo**, escolhendo formato, orientação, escala e unidade da planta.
28. Use **Exportar relatório** para abrir no Excel os dados do projeto e suas pendências.
29. Use **Lista de materiais**, confirme a unidade, a reserva e os desníveis por ponto para o orçamento.
30. Depois das análises, use **Memorial descritivo** para gerar o documento com os critérios, os cálculos e as pendências.
31. Use a Central para acompanhar cargas, pendências e distribuição entre fases.

Os dados ficam em `ELECTRICAD_DADOS`, os símbolos em `ELECTRICAD_PONTOS`, a fiação em `ELECTRICAD_UNIFILAR`, os contornos em `ELECTRICAD_AMBIENTES`, as etiquetas em `ELECTRICAD_ETIQUETAS_AMBIENTES`, a prancha em `ELECTRICAD_PRANCHA`, a legenda em `ELECTRICAD_LEGENDA` e o quadro em `ELECTRICAD_QUADRO`.

O círculo vermelho com uma cruz é o marcador de zero relativo do LibreCAD. Ele não é uma entidade do ElectriCAD e não é impresso. Para ocultá-lo, abra **Opções > Preferências do aplicativo > Aparência > Vista gráfica** e marque **Ocultar o marcador de zero relativo** (Alt+Z dentro dessa janela).

## Limitações atuais

A medição automática pode reconstruir os limites pelas linhas das paredes e sugerir fechamentos de vãos alinhados, sujeitos a revisão. Blocos e arcos não são reconstruídos; ambientes integrados, contornos internos e limites abertos precisam ser conferidos. O modo de contornos existentes e o comando **Criar contorno de ambiente** permanecem disponíveis para esses casos. O medidor pode encontrar detalhes fechados na camada escolhida, por isso a prévia deve ser conferida. A detecção de ambientes lê TEXT/MTEXT e usa proximidade; a atribuição por contorno evita atravessar limites, mas depende de uma polilinha fechada correta para cada cômodo. Cada caixa de passagem pertence a um único circuito; uma caixa física compartilhada por circuitos diferentes ainda deve ser representada por um ponto técnico para cada circuito. Quando origem e destino estão dentro do mesmo contorno de ambiente, o traçado automático contorna as reentrâncias pelo interior do cômodo, apoiando-se nos vértices do contorno. Com a opção de paredes ativada, as ligações elegíveis usam os eixos das faces retas reconhecidas na camada escolhida. Luminárias de teto usam ramais perpendiculares até paredes visíveis e conectadas; pontos de piso, alimentadores e percursos manuais mantêm os critérios próprios. No modo Somente paredes, trechos sem rota ficam esquemáticos e marcados para revisão; o modo automático pode usar teto ou percurso misto, sem validar a estrutura nem deduzir alturas; o recurso não identifica portas nem resolve passagens por lajes. Consulte a seção Fiação pelo interior das paredes. A lista de materiais soma ao percurso do plano o desnível de cada ponto, a partir de uma tabela editável por variante de símbolo. Os valores iniciais supõem tomadas alimentadas pelo piso e iluminação e comandos pelo teto; confira-os para o seu projeto, porque o plugin não deduz o pé-direito nem por onde o eletroduto desce. Ligações internas de caixa continuam fora da conta; use a reserva para representá-las. O agrupamento de eletrodutos compartilhados é geométrico: ele reconhece percursos coincidentes na planta, mas não sabe se dois trechos próximos estão de fato no mesmo duto ou em dutos paralelos distintos; ajuste a tolerância conforme o projeto. O balanceamento é uma sugestão automática e não substitui o dimensionamento do projeto. A queda de tensão considera resistência, reatância, a corrente que realmente percorre cada trecho e a parcela do alimentador, mas continua sem modelo térmico do cabo e sem a queda a montante do próprio quadro, na entrada da concessionária. A corrente do alimentador é a soma das correntes de projeto dos circuitos, sem fator de simultaneidade. A reatância é um valor único informado para todos os condutores, e não uma tabela por seção e método de instalação. Quando os pontos não têm potência própria, a corrente do circuito é rateada igualmente entre eles. O dimensionamento assistido calcula o fator de correção a partir da temperatura ambiente informada e do agrupamento contado na planta, usando tabelas editáveis. As tabelas iniciais são valores de partida para cabo de PVC em eletroduto e precisam ser conferidas contra a norma e o método de instalação do projeto, que o plugin não deduz. O agrupamento considera circuitos que dividem o mesmo eletroduto pelo critério geométrico já usado no dimensionamento dos dutos. Os limites do planejador automático de circuitos são informados pelo usuário e a sugestão precisa ser revisada antes do dimensionamento. Os fatores de demanda são informados manualmente. O dimensionamento do alimentador usa a mesma estimativa resistiva da queda de tensão. A entrada de serviço depende da tabela de categorias informada: o plugin não traz a de nenhuma concessionária, e a demanda comparada com os limites é a do cálculo do plugin, pelos fatores informados, e não o método próprio de cada concessionária. A verificação de DR e DPS confronta o quadro configurado com regras editáveis, mas não dimensiona os dispositivos: a classe, a corrente de descarga e o nível de proteção do DPS, e o tipo do DR, dependem de dados que o plugin não conhece. A análise de curto-circuito usa o método simplificado das impedâncias, com a corrente presumida na origem informada pelo projetista; ela não inclui contribuição de motores, assimetria inicial nem impedância de arco. A verificação térmica usa o tempo de eliminação da falta informado pelo projetista, e não a curva real da proteção. A seletividade verificada é apenas amperimétrica: ela compara a relação entre correntes nominais e o limite acima do qual o disjuntor geral também atua, mas não considera a sobreposição das curvas tempo-corrente nem as tabelas de seletividade do fabricante. O memorial descritivo herda todas essas limitações, porque reúne os resultados das mesmas análises; o texto descritivo é padrão, e a especificação de condutores, eletrodutos e aterramento é a informada na janela, sem verificação. O projeto final deve ser revisado pelo responsável técnico.

## Compilação e testes

Dependências usadas:

- Qt 5.15.2;
- Visual Studio 2026;
- código-fonte do LibreCAD na tag `v2.2.1.5`.

Execute:

```bat
build-plugin.cmd
build-tests.cmd
```

