# Licenciamento e redistribuição

O proprietário confirmou em **05/12/2026** a licença **MIT** para o código próprio do **Asno - Sanitize Names Only**. O texto integral em `LICENSE` é a licença vigente. Preserve o aviso de autoria e o texto da licença nas cópias e partes substanciais, conforme seus termos.

## Componentes de terceiros

A licença MIT do Asno não relicencia os componentes de terceiros. Consulte `THIRD_PARTY_NOTICES.txt`, `licenses/`, `build-ui-packages.lock.json` e `sbom.cdx.json`.

- nlohmann/json: MIT; RE2: BSD; Abseil: Apache 2.0.
- SQLite: domínio público; ICU é fornecido pelo Windows e não é redistribuído aqui.
- Runtimes LLVM/MinGW: termos e exceções próprios preservados em `licenses/`.
- .NET: licença e avisos de terceiros preservados em `licenses/dotnet/` e nos pacotes NuGet correspondentes.
- Windows App SDK/WinUI e demais componentes Microsoft: aplicam-se os contratos incluídos em `licenses/nuget/`, inclusive os termos de uso e redistribuição de código distribuível. Não se deve tratá-los como código próprio sob MIT.

O Windows App SDK permite redistribuir os arquivos colocados junto ao aplicativo pelo pacote NuGet, incluindo implantação self-contained, sob os requisitos do seu contrato. Ao utilizar ou redistribuir esta distribuição binária, você deve concordar e cumprir os termos aplicáveis dos componentes Microsoft incluídos, que protegem esses componentes e a Microsoft. Esses termos são adicionais para os respectivos componentes e não restringem a licença MIT do código próprio. Redistribuidores devem repassar integralmente os contratos e avisos, inclusive seus requisitos para usuários finais e distribuidores. Não há alegação de endosso da Microsoft ou do PowerToys.

## Identidade visual

Nome: **Asno - Sanitize Names Only**. Slogan: **Stubborn by design. Safe by default.** Imagem: asno sem rédea.

A licença do código não concede automaticamente direitos sobre a marca, o slogan ou a ilustração. Os recursos visuais acompanham a distribuição para identificar o aplicativo; podem ser mantidos sem alterações na redistribuição deste pacote. Outros usos da identidade visual exigem autorização específica do titular. Preserve a distinção entre uma versão oficial e uma versão modificada.

## Conferência desta distribuição

Os textos de licença e avisos locais das dependências foram incluídos no pacote. Trata-se de uma conferência de empacotamento, não de uma certificação jurídica, auditoria externa de segurança ou garantia de ausência de vulnerabilidades. O programa é fornecido nos termos de garantia e responsabilidade das respectivas licenças.

Referências: [MIT/OSI](https://opensource.org/license/mit) e [implantação self-contained do Windows App SDK](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/self-contained-deploy/deploy-self-contained-apps). Os contratos integrais incluídos prevalecem sobre este resumo.
