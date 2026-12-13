# Asno - Sanitize Names Only

**Stubborn by design. Safe by default.**

<img src="src/desktop-winui/Assets/asno-mark.jpg" alt="Asno sem rédea" width="128" />

Prévia pública de desenvolvimento **0.3.2** para Windows x64. Normaliza nomes de arquivos e pastas por perfis, apresenta conflitos/candidatos a duplicata e aplica alterações confirmadas com diário, quarentena e restauração revisada.

## Estado da distribuição

A submissão à Microsoft Store está em preparação. O pacote foi validado no upload; **certificação, publicação e instalação do menu moderno ainda não foram concluídas**. Este repositório não anuncia uma versão estável ou certificada. Quando disponível, o download oficial será indicado aqui.

Use cópias artificiais para testar e mantenha backup independente antes de lotes importantes. Operações de alteração são restritas a NTFS local em unidade fixa, sem rede, nuvem, reparse points ou diretórios case-sensitive. Máximo de 10 mil entradas/32 MiB por plano. Diário e quarentena não recuperam perda física do volume.

## Testar e enviar feedback

- [Relatar um problema](https://github.com/daniel-couto/asno-sanitizes-names-only/issues/new/choose): informe versões, passos, resultado esperado e nomes fictícios de exemplo.
- [Sugerir uma melhoria](https://github.com/daniel-couto/asno-sanitizes-names-only/issues/new/choose): descreva o caso de uso e o comportamento desejado.

Revise anexos antes de compartilhar: planos, relatórios e histórico podem conter nomes/caminhos privados. Não envie arquivos pessoais, credenciais ou diários completos em issues públicas. Preserve diário/quarentena ao investigar falhas de recuperação. Não publique detalhes de vulnerabilidades em uma issue pública; o canal privado de segurança ainda está sendo definido.

## Compilar

Motor/CLI/Shell em C++20; interface WinUI 3 em C#/.NET 10. Os bootstraps baixam dependências fixadas e verificam hashes, mantendo ferramentas locais.

```powershell
python tools/bootstrap.py
python -m pip install --target .tools/python-tools cmake==3.31.6 ninja==1.11.1.4
./tools/build.ps1 -Test
python tools/bootstrap-ui.py
```

O script WinUI espera os binários nativos em `build/cmake-llvm`. Prepare esse preset antes de publicar a interface:

```powershell
$asnoCmake = Join-Path $PWD '.tools/python-tools/cmake/data/bin/cmake.exe'
$asnoNinja = Join-Path $PWD '.tools/python-tools/bin/ninja.exe'
$asnoWindres = Join-Path $PWD '.tools/llvm-mingw-20261117-ucrt-x86_64/bin/llvm-windres.exe'
& $asnoCmake --preset llvm-portable "-DCMAKE_MAKE_PROGRAM=$asnoNinja" "-DCMAKE_RC_COMPILER=$asnoWindres"
& $asnoCmake --build --preset llvm-portable --parallel 3
./tools/build-ui.ps1 -Publish
```

Se sua instalação do pip colocar o Ninja em `Scripts/ninja.exe` ou `ninja/data/bin/ninja.exe` sob `.tools/python-tools`, ajuste `$asnoNinja`. A alternativa Win32 e os testes nativos são produzidos por `build.ps1`; o workflow do GitHub verifica essa parte do projeto.

Os executáveis de laboratório/fault workers não são destinados à distribuição. Os scripts de geração de pacotes no desenvolvimento podem depender de artefatos/avisos de uma distribuição anterior; esta exportação cobre compilação e testes do código, não uma reprodução já validada da submissão da Store.

## Licenças

Código próprio: [MIT](LICENSE). Dependências e identidade visual: [licenciamento](LICENSING.md). A imagem atual é o asno sem rédea. Não há endosso ou integração oficial com PowerToys/PowerRename. Certificados, credenciais, dados locais e ferramentas baixadas não fazem parte da exportação pública.

## Guia do aplicativo

[Apresentação e funcionamento](https://danielcouto.dev.br/asno/) · [Documentação](documentation/index.rst). Fontes preparados para Read the Docs; o endereço hospedado será acrescentado após a primeira publicação confirmada.
