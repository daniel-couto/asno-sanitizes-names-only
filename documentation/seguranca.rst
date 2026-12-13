Segurança e recuperação
====================================================================================================

Limites da prévia
----------------------------------------------------------------------------------------------------

As alterações são restritas a NTFS local em unidade fixa. Rede, nuvem, reparse points e diretórios case-sensitive não fazem parte do escopo de alteração suportado. Um plano aceita no máximo 10 mil entradas e 32 MiB. A interface e o motor podem recusar operações fora desses limites.

Prévia e recuperação
----------------------------------------------------------------------------------------------------

O fluxo usa plano revisado, confirmação, diário persistente e quarentena no mesmo volume. Uma restauração também exige análise: alterações posteriores e novos conflitos podem impedir o retorno ao estado anterior. Ao investigar uma falha, preserve o diário e a quarentena.

Esses mecanismos reduzem risco, mas não substituem backup independente e não recuperam perda física do volume. Nenhum renomeador oferece garantia absoluta contra falhas de hardware, energia ou ações concorrentes.

Privacidade no feedback
----------------------------------------------------------------------------------------------------

Use nomes fictícios e arquivos artificiais nas reproduções. Revise capturas e relatórios antes de compartilhá-los. Não envie credenciais, arquivos pessoais ou diários completos em issues públicas. O canal privado para vulnerabilidades ainda está sendo definido; não publique detalhes de exploração no rastreador público.
