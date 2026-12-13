Como funciona
====================================================================================================

Do perfil à execução
----------------------------------------------------------------------------------------------------

1. Selecione arquivos ou pastas e escolha um perfil. A recursão depende das opções do perfil.
2. Ajuste as regras e sua ordem. No editor, os itens podem ser reordenados arrastando com o mouse.
3. Gere a prévia: revise nomes propostos, colisões, proteções e ações de limpeza.
4. Confirme apenas o plano revisado. Arquivos que mudaram desde a análise podem impedir a operação.
5. Consulte o relatório e o histórico. Se necessário, gere e revise um plano de restauração.

Regras de nomes
----------------------------------------------------------------------------------------------------

As opções incluem caixa de letras, acentos, transliteração Unicode, caracteres especiais, espaços, hífens e underscores (``_``). Preservar, substituir e remover são escolhas diferentes: use o perfil adequado ao seu acervo. A extensão tem tratamento próprio; confira o resultado completo na prévia.

A ordem muda o resultado. Por exemplo, reduzir espaços repetidos antes de convertê-los em hífens evita que três espaços virem três hífens. A ordem explícita do perfil prevalece; o aplicativo não deve ser interpretado como um corretor automático de toda combinação conflitante.

Exemplo ilustrativo de perfil com minúsculas, remoção de acentos e separadores:

.. code-block:: text

   Relatório de Ação — Versão Final.pdf
   relatorio-de-acao-versao-final.pdf

Esse exemplo não representa todos os perfis. A demonstração no site transforma somente texto no navegador e não executa o motor nativo.

Conflitos, duplicatas e semelhança
----------------------------------------------------------------------------------------------------

Uma colisão ocorre quando duas entradas teriam o mesmo destino. A política padrão preserva os arquivos com sufixos, que podem usar hash curto e ser ampliados para evitar outra colisão. Pastas conflitantes também têm política própria.

A detecção de duplicatas é opcional, com escopo e inclusão de extensões diferentes configuráveis. Hash ajuda a selecionar candidatos; comparação byte a byte e compatibilidade de metadados fazem parte das verificações de segurança. Mesmo nome não comprova duplicidade. Bytes idênticos, lidos de forma estável pelo mesmo algoritmo, produzem o mesmo hash; conteúdos semanticamente equivalentes podem ter bytes e hashes diferentes.

Similaridade de nomes e comparadores de conteúdo são análises distintas. Um percentual é indicação para revisão, não prova de identidade nem autorização para apagar. Sequências numéricas podem ter significado, como capítulos e fotografias. Nem todo formato dispõe de comparação semântica; não há percentual universal de semelhança.

Limpeza e proteção
----------------------------------------------------------------------------------------------------

O perfil pode identificar extensões e substrings indesejadas e definir substrings ou caminhos protegidos. Proteções prevalecem sobre a limpeza; confira o alvo da comparação e a sensibilidade a maiúsculas do perfil. O perfil fornecido usa quarentena, sem exclusão permanente nem esvaziamento automático.

Relatórios
----------------------------------------------------------------------------------------------------

O perfil configura geração, verbosidade e destino do relatório. Nomes e caminhos podem aparecer nesses arquivos. O diário de execução atende à recuperação e não deve ser confundido com o relatório legível.
