Grupos de revisão de arquivos — 0.4.0
====================================================================================================

1. Adicione arquivos ou pastas e selecione o perfil.
2. Marque **Analisar grupos de revisão** e clique em **1. Gerar prévia**. Esta análise é opcional: lê conteúdo e pode demorar. O orçamento para calcular hashes é de 8 GiB; a confirmação byte a byte exige leitura adicional. Cobertura incompleta aparece nos avisos.
3. Abra **Grupos para revisão…**. Os arquivos continuam nos lugares originais.
4. Marque somente os arquivos que deseja isolar e clique em **Preparar isolamento selecionado**. Isso gera outra prévia, sem executar movimentos.
5. Revise todas as ações do novo plano. Dê duplo clique no item para conferir o destino de isolamento. **Aplicar plano…** executará também as outras alterações previstas; a confirmação continua obrigatória.
6. Consulte o histórico e use a restauração revisada quando necessário.

.. figure:: images/03-grupos-revisao.jpg
   :alt: Janela real de grupos com duplicatas exatas, nomes iguais com bytes diferentes e possíveis versões em outros formatos.
   :width: 100%

   Tela real da versão 0.4.0 no laboratório, somente com arquivos artificiais.

Categorias
----------------------------------------------------------------------------------------------------

**Duplicatas exatas:** tamanho e SHA-256 selecionam candidatos; a comparação byte a byte confirma igualdade. Marque as cópias a isolar e deixe pelo menos uma desmarcada. A prévia seguinte identifica a cópia preservada. Proteções, hard links, dados adicionais NTFS e incompatibilidade de permissões podem bloquear o isolamento como duplicata.

**Mesmo nome e extensão, conteúdo diferente:** agrupa ocorrências encontradas em pastas distintas dentro do escopo. O nome original é comparado com normalização Unicode NFC e sem distinguir maiúsculas. Tamanhos ou hashes diferentes comprovam diferença de bytes. Quando a análise não consegue concluir, o grupo fica identificado como comparação incompleta.

**Mesmo nome, extensões diferentes:** indica possíveis versões em outros formatos. Não comprova equivalência de livros, fotos ou outros conteúdos. Um PDF, EPUB ou CBZ pode ter páginas ou qualidade diferentes. É permitido isolar todas essas ocorrências para comparação, por seleção explícita, exceto quando também pertencem a um grupo de duplicatas exatas que exige preservar uma cópia.

Um arquivo pode aparecer em mais de uma categoria. A seleção é única por arquivo; a janela indica quando ele já foi listado em outro grupo. As raízes selecionadas só são combinadas se essa opção estiver habilitada no perfil.

Pastas e recuperação
----------------------------------------------------------------------------------------------------

Os movimentos de revisão ficam em ``.asno-quarantine/<operação>/revisao/<categoria>/<grupo>/``, separados da quarentena comum de limpeza. O nome recebe um identificador para evitar sobrescrita. Os destinos aparecem no plano e no diário. Essa pasta é excluída de novas varreduras e não deve ser apagada manualmente durante uma investigação.

O isolamento mantém os arquivos no mesmo volume: **não libera espaço**. Não existe exclusão permanente ou limpeza automática dessa área. O Asno não abre nem executa os arquivos para testar seu conteúdo. Se você os modificar depois de isolá-los, a restauração pode exigir revisão ou ser bloqueada. Preserve backup independente.

Na CLI
----------------------------------------------------------------------------------------------------

O comando ``plan`` aceita ``--review-analysis``. Para preparar isolamento, acrescente ``--review-file`` com um arquivo JSON contendo um array de caminhos absolutos pertencentes aos grupos. Esse arquivo apenas solicita ações; o motor revalida o escopo, as proteções e a cópia preservada, gera um novo plano e exige aprovação do digest na aplicação. Alterar o plano em um editor não concede autorização.

Distribuição
----------------------------------------------------------------------------------------------------

`GitHub público <https://github.com/daniel-couto/asno-sanitizes-names-only>`_ contém fontes e feedback. **Microsoft Store: em preparação**, sem publicação ou certificação anunciada. O candidato 0.4.0 usa versão técnica MSIX 1.0.400.0. A preparação do arquivo não comprova instalação validada com identidade da Store.
