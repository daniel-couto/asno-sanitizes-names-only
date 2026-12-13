Modos de uso e capacidades
====================================================================================================

Escolha um modo de entrada
----------------------------------------------------------------------------------------------------

**Interface gráfica:** indicada para montar seleções, configurar perfis, examinar nomes e análises, confirmar o plano e consultar histórico. É o caminho do :doc:`tutorial`.

**Explorer, menu clássico:** integração opcional com seleção de arquivos/pastas e perfis favoritos. A configuração fica em **Menu do Explorer…**. Sua disponibilidade depende da instalação. Confira os favoritos e a recursão antes de usar uma seleção de pastas.

**Explorer, menu moderno:** implementação em preparação para distribuição assinada. Ainda depende da Store e de testes do pacote instalado. Não é apresentado como pronto para instalação pública.

**CLI, para usuários técnicos:** o motor também oferece comandos separados para normalizar texto, gerar planos, aplicar planos aprovados e recuperar operações. Consulte a ajuda do executável e os exemplos no repositório. A aprovação de um plano é vinculada ao seu digest; não automatize a confirmação sem revisar a seleção e as ações.

Um exemplo que apenas calcula um nome, sem renomear um arquivo:

.. code-block:: powershell

   .\asno.exe normalize --name "Relatório Final.txt"

O resultado depende do perfil. Para uso em lote, prefira começar pela interface e por cópias artificiais.

O que a prévia oferece
----------------------------------------------------------------------------------------------------

* Perfis reutilizáveis com revisão, importação/exportação e regras ordenadas.
* Caixa, acentos, cedilha, transliteração Unicode, caracteres especiais, espaços, hífens, underscores e regras de substituição configuráveis.
* Seleção de arquivos/pastas e recursão por perfil; prévia de destino, ação e motivo antes da execução.
* Tratamento de colisões para preservar entradas distintas com sufixos; análise opcional de duplicatas, incluindo configuração para extensões diferentes.
* Similaridade de nomes e comparadores de conteúdo disponíveis como análises separadas. Nem todo formato possui comparador semântico.
* Limpeza por extensão/substrings, com exceções e caminhos protegidos, usando quarentena no fluxo suportado.
* Relatórios configuráveis, histórico, diário e restauração revisada.

O que não deve ser presumido
----------------------------------------------------------------------------------------------------

Um percentual de semelhança não garante duplicidade. Fotos, áudio e PDF não contam com uma comparação semântica universal pronta. O Asno não converte formatos de documentos nem organiza o significado do conteúdo. O nome da marca não deve ser entendido como ausência de ações de limpeza: habilitá-las pode mover arquivos para quarentena.

As operações de alteração têm escopo restrito a NTFS local em unidade fixa e limites descritos em :doc:`seguranca`. Não há integração oficial ou endosso do PowerToys. Um instalador público certificado, o menu moderno distribuído e atualizações automáticas não são anunciados como concluídos.

Onde obter e acompanhar
----------------------------------------------------------------------------------------------------

**Microsoft Store — em breve.** O canal está em preparação; ainda não há link público de instalação habilitado.

`GitHub público <https://github.com/daniel-couto/asno-sanitizes-names-only>`_: fontes, build, testes e feedback. `Página do aplicativo <https://danielcouto.dev.br/asno/>`_: apresentação e disponibilidade. Consulte :doc:`disponibilidade` antes de baixar ou compilar.
