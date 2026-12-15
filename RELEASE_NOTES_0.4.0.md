# Asno 0.4.0 — prévia

Grupos opcionais para revisar duplicatas exatas, nomes iguais com bytes diferentes e possíveis versões em extensões diferentes. Seleção explícita de arquivos para isolamento, nova prévia e confirmação antes de mover. Pelo menos uma cópia exata deve ser preservada. Dados adicionais e proteções continuam sendo verificados.

Isolamento separado por operação/categoria/grupo sob `.asno-quarantine`, com diário e restauração revisada. Sem exclusão permanente, purga automática, equivalência semântica universal ou execução automática dos arquivos. O isolamento não libera espaço.

Análise de hashes limitada a 8 GiB por prévia, com leitura integral adicional e aviso de cobertura parcial. Comparações de nome consideram NFC e ignoram caixa, dentro do escopo selecionado. Interface WinUI e CLI (`plan --review-analysis --review-file`) disponíveis; interface Win32 alternativa mantém o fluxo anterior.

Microsoft Store e menu moderno ainda dependem da distribuição assinada e dos testes com identidade. O pacote MSIX preparado não é um instalador público certificado. Leia o guia antes de usar; comece por arquivos artificiais e mantenha backup independente.
