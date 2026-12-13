Tutorial: seu primeiro lote
====================================================================================================

Este roteiro usa a interface WinUI 3 da prévia 0.3.2. As capturas são reais, produzidas com arquivos de demonstração. A resolução, o tema e alguns detalhes podem variar no seu Windows. Clique nas imagens para ampliar.

Antes de começar
----------------------------------------------------------------------------------------------------

O aplicativo é para Windows x64. A distribuição pela **Microsoft Store está em preparação**: ainda não há link público de instalação aprovado. Enquanto isso, desenvolvedores podem consultar os `fontes e as instruções de compilação no GitHub <https://github.com/daniel-couto/asno-sanitizes-names-only#compilar>`_. Compilar requer as ferramentas indicadas no README; não equivale a instalar pela Store.

Crie uma pasta de teste em NTFS local e coloque cópias descartáveis de três arquivos, por exemplo:

.. code-block:: text

   Minhas   Anotações.txt
   Projeto - Revisão.txt
   RELATÓRIO Final!.txt

Evite usar documentos únicos no primeiro teste. Mantenha backup independente dos arquivos importantes.

1. Adicionar a seleção
----------------------------------------------------------------------------------------------------

Abra o Asno e escolha **Adicionar arquivos…** para arquivos individuais ou **Adicionar pasta…** para uma pasta. Você pode montar uma seleção e usar **Limpar seleção** para recomeçar. A recursão é definida pelo perfil: selecionar uma pasta não deve ser interpretado como consentimento para todas as subpastas sem conferir essa opção.

2. Escolher e testar um perfil
----------------------------------------------------------------------------------------------------

No campo **Perfil**, selecione a configuração desejada. **Configurar perfil…** abre o editor. Para um primeiro teste, mantenha limpeza e busca de duplicatas desativadas e concentre-se nos nomes.

.. figure:: images/02-configuracao.png
   :alt: Editor Configurar perfil na aba Nomes, com opções de caixa, acentuação, cedilha, underscore, espaços e teste de nome.
   :width: 100%

   Configuração real: a aba Nomes permite testar o resultado antes de salvar a revisão.

Na aba **Nomes**, ajuste caixa das letras, acentuação, cedilha, underscore (``_``) e espaços internos. Use **Nome para testar** e **Testar nome e mostrar etapas** para conferir cada transformação. A cedilha tem opção independente dos outros acentos.

Na aba **Regras e ordem**, arraste a alça à esquerda do item para mudar sua posição. A ordem é significativa: reduzir espaços antes de convertê-los em hífens evita sequências de hífens. Confira o teste novamente após reordenar. Uma regra posterior pode alterar o resultado de uma anterior.

As outras abas atendem a finalidades distintas:

* **Duplicatas:** comparação exata, escopo, inclusão de extensões diferentes, critérios para preservar uma cópia e análises opcionais de similaridade.
* **Limpeza e proteção:** extensões ou substrings indesejadas e exceções protegidas. Proteções prevalecem sobre a limpeza.
* **Perfil e relatório:** identificação do perfil, escopo/recursão e opções de relatório. É possível salvar como novo perfil independente.

Clique em **Salvar revisão** para manter a configuração ou **Cancelar** para sair sem salvar. **Importar perfil…** e **Exportar perfil…** permitem reutilizar configurações; revise as regras importadas antes de aplicá-las.

3. Gerar e interpretar a prévia
----------------------------------------------------------------------------------------------------

Clique em **1. Gerar prévia**. Isso analisa a seleção e monta o plano; não é o comando que aplica as alterações.

.. figure:: images/01-previa.png
   :alt: Janela principal com três nomes originais, nomes propostos, ação Renomear, motivo e botões Gerar prévia, Aplicar plano, Histórico e Ver análises.
   :width: 100%

   Prévia real com arquivos artificiais: original, proposta, ação e motivo aparecem juntos.

Confira cada **nome original → nome proposto**, a **ação** e o **motivo**. Na captura, o perfil produz ``minhas-anotacoes.txt``, ``projeto-revisao.txt`` e ``relatorio-final.txt``. Outros perfis podem produzir resultados diferentes.

Dê duplo clique em um item para conferir caminhos e etapas. Use **Ver análises…** para examinar os resultados disponíveis. Um candidato a duplicata ou um nome semelhante exige revisão; isso não comprova que uma cópia possa ser descartada.

Selecione itens na lista e use **Excluir itens do plano** para retirá-los desse lote; esse comando altera o plano, não apaga os arquivos selecionados. **Reincluir itens** permite revê-los. Se mudar a seleção ou o perfil, gere uma nova prévia antes de aplicar.

4. Aplicar o plano revisado
----------------------------------------------------------------------------------------------------

Somente após revisar, clique em **2. Aplicar plano…**. O diálogo informa a quantidade de itens e etapas. **Voltar** permite continuar a revisão; **Aplicar plano revisado** confirma a execução.

Itens marcados para descarte vão para quarentena; não há exclusão permanente nesse fluxo. Arquivos alterados após a análise ou condições fora do escopo suportado podem bloquear a execução. Não execute outro renomeador sobre a mesma seleção durante o processo.

Se precisar interromper, use **Cancelar operação** e aguarde o encerramento em uma etapa segura. Cancelamento não significa que todas as etapas anteriores tenham sido desfeitas. Consulte o histórico para conhecer o estado efetivo.

5. Relatório e restauração
----------------------------------------------------------------------------------------------------

Abra **Histórico e restauração…**, escolha a operação e use **Ver relatório** para examinar o resultado. O relatório legível e o diário de recuperação têm funções diferentes; preserve ambos ao investigar uma falha.

Para recuperar uma operação elegível, use **Conferir restauração**, revise os caminhos propostos e confirme em **Restaurar estas alterações** somente se o plano estiver correto. Mudanças posteriores podem impedir a recuperação ou criar conflitos. Diário e quarentena não substituem backup e não protegem contra perda física do volume.

Próximo passo
----------------------------------------------------------------------------------------------------

Veja :doc:`recursos` para os modos de uso e :doc:`seguranca` para os limites. Envie problemas com nomes fictícios pelos `formulários do GitHub <https://github.com/daniel-couto/asno-sanitizes-names-only/issues/new/choose>`_. A instalação pela **Microsoft Store permanece em breve**; a :doc:`disponibilidade` será atualizada quando o download estiver publicado.
