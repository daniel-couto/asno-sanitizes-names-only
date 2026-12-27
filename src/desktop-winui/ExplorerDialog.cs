using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using System.Text.Json.Nodes;

namespace ASNO.Desktop;
internal sealed class ExplorerDialog : ContentDialog
{
    private readonly WorkerClient worker;
    private readonly JsonArray catalog;
    private readonly List<(CheckBox Input, JsonObject Reference)> choices = new();
    private readonly InfoBar status = new() { IsOpen = true, IsClosable = false, Title = L.T("Verificando integração…") };
    private readonly Button save = new() { Content = L.T("Salvar apenas os favoritos") };
    private readonly Button enable = new() { Content = L.T("Salvar favoritos e ativar menu") };
    private readonly Button disable = new() { Content = L.T("Desativar integração") };
    private bool loading, initialized;
    private bool packaged;
    public ExplorerDialog(XamlRoot root, WorkerClient worker, JsonArray catalog)
    {
        this.worker = worker; this.catalog = catalog; XamlRoot = root; Title = L.T("Menu de contexto do Explorer");
        CloseButtonText = L.T("Fechar"); DefaultButton = ContentDialogButton.Close;
        var body = new StackPanel { Spacing = 12 };
        body.Children.Add(status);
        body.Children.Add(new TextBlock { Text = L.T("Escolha até oito perfis. O comando abre a prévia do perfil escolhido para os arquivos ou pastas selecionados. A recursão é definida no perfil."), TextWrapping = TextWrapping.Wrap });
        var list = new StackPanel { Spacing = 8 };
        foreach (var entry in catalog)
        {
            var profile = entry!["profile"]!;
            var reference = new JsonObject { ["id"] = profile["id"]!.DeepClone(), ["revision"] = profile["revision"]!.DeepClone(), ["builtin"] = entry["builtin"]!.DeepClone() };
            var input = new CheckBox { Content = L.F("{0} · revisão {1}", L.ProfileName(profile.AsObject(), entry["builtin"]!.GetValue<bool>()), profile["revision"]) };
            choices.Add((input, reference)); list.Children.Add(input);
        }
        body.Children.Add(new ScrollViewer { Content = list, MaxHeight = 250 });
        var integrationHelp = new TextBlock { Text = L.T("A ativação registra o menu clássico apenas para este usuário. No Windows 11 ele aparece em Mostrar mais opções. O menu principal moderno depende de um pacote com identidade e assinatura. O Explorer não será reiniciado."), TextWrapping = TextWrapping.Wrap };
        body.Children.Add(integrationHelp);
        body.Children.Add(save); body.Children.Add(enable); body.Children.Add(disable); Content = body;
        Loaded += async (_, _) =>
        {
            if (initialized || loading) return;
            await Run(async () =>
            {
                var favorites = (await worker.RunAsync("explorer", "profiles")).AsArray();
                foreach (var (input, reference) in choices) input.IsChecked = favorites.Any(f => f?["id"]?.ToString() == reference["id"]!.ToString() && f?["revision"]?.ToString() == reference["revision"]!.ToString() && (f?["builtin"]?.GetValue<bool>() ?? false) == reference["builtin"]!.GetValue<bool>());
                var integration = await worker.RunAsync("explorer", "status");
                packaged = integration["packaged"]?.GetValue<bool>() ?? false;
                if (packaged)
                {
                    enable.Visibility = disable.Visibility = Visibility.Collapsed;
                    integrationHelp.Text = L.T("Nesta instalação, o Windows gerencia o registro do menu pelo pacote. No Windows 11, ele usa o menu moderno. Salve os favoritos abaixo. Se uma versão portátil também tiver um menu clássico ativo, desative-o a partir daquela instalação para evitar entradas duplicadas.");
                }
                ShowStatus(integration); initialized = true;
            });
        };
        save.Click += async (_, _) => await Save(false);
        enable.Click += async (_, _) => await Save(true);
        disable.Click += async (_, _) => await Run(async () => ShowStatus(await worker.RunAsync("explorer", "disable")));
#if ASNO_UI_TEST
        enable.Visibility = disable.Visibility = Visibility.Collapsed;
        body.Children.Add(new TextBlock { Text = "Laboratório: a ativação real do Explorer está desabilitada neste executável.", TextWrapping = TextWrapping.Wrap });
#endif
    }
    private async Task Save(bool activate) => await Run(async () =>
    {
        var selected = choices.Where(c => c.Input.IsChecked == true).Select(c => (JsonNode?)c.Reference.DeepClone()).ToArray();
        if (selected.Length > 8) throw new InvalidOperationException(L.T("Escolha no máximo oito perfis favoritos."));
        var path = worker.WriteRequest(new JsonArray(selected), "favorites");
        ShowStatus(await worker.RunAsync("explorer", activate ? "enable" : "save", "--profiles-file", path));
        status.Message += L.T(" Os favoritos foram salvos.");
    });
    private async Task Run(Func<Task> action)
    {
        if (loading) return; loading = true; save.IsEnabled = enable.IsEnabled = disable.IsEnabled = false;
        foreach (var c in choices) c.Input.IsEnabled = false;
        try { await action(); }
        catch (Exception failure) { status.Title = L.T("A integração precisa de atenção"); status.Message = L.Engine(failure.Message); status.Severity = InfoBarSeverity.Error; }
        finally { loading = false; save.IsEnabled = enable.IsEnabled = disable.IsEnabled = true; foreach (var c in choices) c.Input.IsEnabled = true; }
    }
    private void ShowStatus(JsonNode value)
    {
        if (value["packaged"]?.GetValue<bool>() == true)
        {
            status.Title = L.T("Integração gerenciada pelo pacote do Windows");
            status.Message = L.T("Os favoritos abrem uma prévia; nenhuma alteração é aplicada silenciosamente. A ordem dos comandos no Explorer é definida pelo Windows.");
            status.Severity = InfoBarSeverity.Informational;
            return;
        }
        bool enabled = value["enabled"]!.GetValue<bool>(), other = value["other_installation"]!.GetValue<bool>();
        status.Title = other ? L.T("O menu pertence a outra instalação do ASNO") : enabled ? L.T("Integração clássica ativa") : L.T("Integração clássica desativada");
        status.Message = other ? L.T("Desative a integração a partir da outra instalação antes de trocar de pasta.") : L.T("O aplicativo verifica a instalação proprietária do registro antes de alterá-lo.");
        status.Severity = other ? InfoBarSeverity.Warning : InfoBarSeverity.Informational;
    }
}
