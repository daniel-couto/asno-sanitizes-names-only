Disponibilidade e Explorer
====================================================================================================

Estado atual
----------------------------------------------------------------------------------------------------

Prévia de desenvolvimento 0.3.2, para Windows x64. Os fontes estão públicos com instruções de compilação e testes no README do GitHub. Esta documentação não anuncia um instalador público disponível.

A Microsoft Store está em preparação. O upload do candidato foi validado; isso não significa certificação, assinatura entregue ou publicação. O menu moderno do Windows ainda depende da distribuição e dos testes de instalação.

Menu de contexto
----------------------------------------------------------------------------------------------------

O projeto tem integração opcional com o menu clássico do Explorer e perfis favoritos. O comportamento depende da instalação e do perfil, inclusive a recursão. O menu moderno está em preparação; não importe certificados de teste nem amplie a confiança do computador para tentar habilitá-lo.

Não há integração ou endosso oficial do PowerToys/PowerRename. São projetos independentes. Não execute dois renomeadores ao mesmo tempo sobre a mesma seleção; reanalise após alterações feitas por outra ferramenta.

Compilação
----------------------------------------------------------------------------------------------------

Consulte as instruções atualizadas no `README do repositório <https://github.com/daniel-couto/asno-sanitizes-names-only#compilar>`_. O núcleo usa C++20; a interface usa WinUI 3, C# e .NET 10. A documentação é compilada separadamente, sem executar operações em arquivos do aplicativo.
