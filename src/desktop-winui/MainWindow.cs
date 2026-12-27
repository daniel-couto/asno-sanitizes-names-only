using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Markup;
using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using Windows.Storage.Pickers;

namespace ASNO.Desktop;
public sealed class PreviewRow
{
    public string Original { get; init; } = "";
    public string Proposed { get; init; } = "";
    public string Action { get; init; } = "";
    public string Reason { get; init; } = "";
    public JsonObject Entry { get; init; } = new();
    public override string ToString() => $"{Original} → {Proposed} · {Action}";
}
internal sealed record ProfileChoice(JsonObject Profile, bool Builtin)
{
    public override string ToString() => L.F("{0} · revisão {1}", L.ProfileName(Profile, Builtin), Profile["revision"]);
}
public sealed class MainWindow : Window
{
    private readonly WorkerClient worker;
    private readonly ObservableCollection<string> selection = new();
    private readonly ComboBox profiles = new() { MinWidth = 290, Header = L.T("Perfil") };
    private readonly ListView preview = new() { SelectionMode = ListViewSelectionMode.Single };
    private readonly InfoBar notice = new() { IsOpen = true, IsClosable = false, Title = L.T("Adicione arquivos ou pastas para começar.") };
    private readonly TextBlock status = new() { TextWrapping = TextWrapping.Wrap };
    private readonly ProgressRing progress = new() { Width = 24, Height = 24, IsActive = false };
    private readonly List<Control> controls = new();
    private Button apply = null!, cancel = null!;
    private readonly CheckBox reviewAnalysis = new() { Content = L.T("Analisar grupos de revisão (hashes até 8 GiB; leitura integral adicional)"), IsChecked = false };
    private string[] reviewPaths = Array.Empty<string>();
    private JsonObject profile = new(), plan = new();
    private string? planPath;
    private bool busy, closing;
    private readonly string[] arguments;
    private bool startupSelectionConsumed;
    private readonly List<string> testPaths = new();
    private readonly HashSet<string> excludedEntries = new(StringComparer.OrdinalIgnoreCase);
    public MainWindow(string[] arguments)
    {
        this.arguments = arguments;
        Title = Branding.Name;
        AppWindow.Resize(new Windows.Graphics.SizeInt32(1280, 820));
        string state = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ASNO");
        int stateArgument = Array.IndexOf(arguments, "--state");
        if (stateArgument >= 0 && stateArgument + 1 < arguments.Length) state = arguments[stateArgument + 1];
#if ASNO_UI_TEST
        var buildRoot = Directory.GetParent(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar));
        if (buildRoot?.Name != "build") throw new InvalidOperationException("O laboratório exige uma pasta de saída dentro de build.");
        var fixture = Path.Combine(buildRoot.FullName, "winui-fixtures", Guid.NewGuid().ToString("N"));
        var input = Path.Combine(fixture, "input"); Directory.CreateDirectory(input);
        File.WriteAllText(Path.Combine(fixture, "ASNO_TEST_FIXTURE"), "Somente arquivos artificiais de teste.");
        File.WriteAllText(Path.Combine(input, "AÇÃO__ Praia!.TXT"), "one\nsame\n");
        File.WriteAllText(Path.Combine(input, "acao__ praia.txt"), "two\nsame\n");
        File.WriteAllText(Path.Combine(input, "Cópia 1.txt"), "exact\n");
        File.WriteAllText(Path.Combine(input, "Copia 2.txt"), "exact\n");
        File.WriteAllText(Path.Combine(input, "FOTO___ - TESTE.jpg"), "artificial fixture, not an actual photo");
        Directory.CreateDirectory(Path.Combine(input, "versao-a"));
        Directory.CreateDirectory(Path.Combine(input, "versao-b"));
        File.WriteAllText(Path.Combine(input, "versao-a", "livro.pdf"), "artificial first version");
        File.WriteAllText(Path.Combine(input, "versao-b", "livro.pdf"), "artificial second longer version");
        File.WriteAllText(Path.Combine(input, "versao-b", "livro.epub"), "artificial alternative format");
        state = Path.Combine(fixture, "state"); testPaths.Add(input);
        Title = "ASNO WinUI — laboratório com arquivos artificiais";
#endif
        worker = new WorkerClient(state);
        L.Initialize(state, L.Preference);
        worker.Progress += item => DispatcherQueue.TryEnqueue(() => status.Text = L.Engine(item["message"]?.ToString() ?? L.T("Processando arquivos…")));
        worker.RunningChanged += running => DispatcherQueue.TryEnqueue(() => { cancel.IsEnabled = running; progress.IsActive = running; });
        var root = new Grid { Padding = new Thickness(24), RowSpacing = 16 };
        root.Background = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["ApplicationPageBackgroundThemeBrush"];
        for (int i = 0; i < 5; i++) root.RowDefinitions.Add(new RowDefinition { Height = i == 3 ? new GridLength(1, GridUnitType.Star) : GridLength.Auto });
        var brand = new Grid { ColumnSpacing = 16 };
        brand.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        brand.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        var mark = new Image
        {
            Width = 72, Height = 72,
            Stretch = Microsoft.UI.Xaml.Media.Stretch.Uniform,
            Source = new Microsoft.UI.Xaml.Media.Imaging.BitmapImage(new Uri(Path.Combine(AppContext.BaseDirectory, "Assets", "asno-mark.jpg"))) { DecodePixelWidth = 144 }
        };
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(mark, "Asno");
        brand.Children.Add(mark);
        var brandText = new StackPanel { Spacing = 4, VerticalAlignment = VerticalAlignment.Center };
        brandText.Children.Add(new TextBlock { Text = Branding.Name, FontSize = 28, FontWeight = Microsoft.UI.Text.FontWeights.SemiBold, TextWrapping = TextWrapping.Wrap });
        brandText.Children.Add(new TextBlock { Text = Branding.Slogan, FontSize = 14, Opacity = 0.8, TextWrapping = TextWrapping.Wrap });
        Grid.SetColumn(brandText, 1); brand.Children.Add(brandText); root.Children.Add(brand);
        var toolbar = new StackPanel { Spacing = 10 };
        var selectionsToolbar = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        var profileToolbar = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        var addFilesButton = Button(L.T("Adicionar arquivos…"), AddFiles);
        selectionsToolbar.Children.Add(addFilesButton);
        selectionsToolbar.Children.Add(Button("Language / Idioma…", ChooseLanguage));
        selectionsToolbar.Children.Add(Button(L.T("Adicionar pasta…"), AddFolder));
        selectionsToolbar.Children.Add(Button(L.T("Limpar seleção"), () => { selection.Clear(); excludedEntries.Clear(); Invalidate(); return Task.CompletedTask; }));
        profileToolbar.Children.Add(profiles);
        profileToolbar.Children.Add(Button(L.T("Configurar perfil…"), ConfigureNames));
        profileToolbar.Children.Add(Button(L.T("Importar perfil…"), ImportProfile));
        profileToolbar.Children.Add(Button(L.T("Exportar perfil…"), ExportProfile));
        toolbar.Children.Add(selectionsToolbar); toolbar.Children.Add(profileToolbar);
        reviewAnalysis.Checked += (_, _) => Invalidate(); reviewAnalysis.Unchecked += (_, _) => Invalidate();
        controls.Add(reviewAnalysis); toolbar.Children.Add(reviewAnalysis);
        Grid.SetRow(toolbar, 1); root.Children.Add(toolbar);
        Grid.SetRow(notice, 2); root.Children.Add(notice);
        var body = new Grid { ColumnSpacing = 16 };
        body.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(250) });
        body.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        var selected = new ListView { ItemsSource = selection, Header = L.T("Seleção"), SelectionMode = ListViewSelectionMode.Multiple };
        controls.Add(selected); body.Children.Add(selected);
        preview.Header = L.T("Nome original → nome proposto · ação e motivo");
        preview.ItemTemplate = (DataTemplate)XamlReader.Load("""
            <DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"><StackPanel Spacing="4" Padding="0,8"><TextBlock Text="{Binding Original}" TextTrimming="CharacterEllipsis"/><TextBlock Text="{Binding Proposed}" FontWeight="SemiBold" TextTrimming="CharacterEllipsis"/><TextBlock Text="{Binding Action}"/><TextBlock Text="{Binding Reason}" Opacity="0.7" TextWrapping="Wrap"/></StackPanel></DataTemplate>
            """);
        preview.DoubleTapped += async (_, _) => { if (!busy && preview.SelectedItem is PreviewRow row) await Guard(() => ShowDecision(row.Entry)); };
        Grid.SetColumn(preview, 1); body.Children.Add(preview); Grid.SetRow(body, 3); root.Children.Add(body);
        var footer = new StackPanel { Spacing = 10 };
        var actions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        actions.Children.Add(Button(L.T("1. Gerar prévia"), GeneratePlan));
        apply = Button(L.T("2. Aplicar plano…"), ApplyPlan); actions.Children.Add(apply);
        cancel = new Button { Content = L.T("Cancelar operação"), IsEnabled = false };
        cancel.Click += (_, _) => { worker.Cancel(); status.Text = L.T("Cancelamento solicitado; aguardando uma etapa segura."); };
        actions.Children.Add(cancel); actions.Children.Add(progress);
        var secondaryActions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10 };
        secondaryActions.Children.Add(Button(L.T("Histórico e restauração…"), History));
        secondaryActions.Children.Add(Button(L.T("Menu do Explorer…"), ExplorerMenu));
        secondaryActions.Children.Add(Button(L.T("Ver análises…"), ShowAnalyses));
        secondaryActions.Children.Add(Button(L.T("Grupos para revisão…"), ShowReviewGroups));
        secondaryActions.Children.Add(Button(L.T("Excluir itens do plano"), () =>
        {
            foreach (var item in preview.SelectedItems.OfType<PreviewRow>()) excludedEntries.Add(item.Entry["source"]!.ToString());
            Invalidate(); return Task.CompletedTask;
        }));
        secondaryActions.Children.Add(Button(L.T("Reincluir itens"), () => { excludedEntries.Clear(); Invalidate(); return Task.CompletedTask; }));
        preview.SelectionMode = ListViewSelectionMode.Multiple;
        footer.Children.Add(actions); footer.Children.Add(secondaryActions); footer.Children.Add(status);
        footer.Children.Add(new TextBlock { Text = L.T("Prévia e confirmação obrigatórias · quarentena recuperável · processamento local"), Opacity = 0.65 });
        Grid.SetRow(footer, 4); root.Children.Add(footer); Content = root;
        profiles.SelectionChanged += (_, _) => { if (profiles.SelectedItem is ProfileChoice choice) { profile = choice.Profile.DeepClone().AsObject(); Invalidate(); } };
        controls.Add(profiles); apply.IsEnabled = false;
        root.Loaded += async (_, _) =>
        {
            if (!startupSelectionConsumed) {
                await Guard(Initialize);
#if ASNO_UI_TEST
                if (arguments.Contains("--review-ui-smoke")) {
                    reviewAnalysis.IsChecked = true;
                    await Guard(async () => {
                        await GeneratePlan();
                        await new ReviewDialog(((FrameworkElement)Content).XamlRoot, plan).ShowAsync();
                    });
                }
#endif
            }
            root.UpdateLayout();
            addFilesButton.Focus(FocusState.Programmatic);
        };
        root.AllowDrop = true;
        root.DragOver += (_, e) =>
        {
            // Leave internal ListView reordering to its own drag/drop handlers.
            if (!e.DataView.Contains(Windows.ApplicationModel.DataTransfer.StandardDataFormats.StorageItems)) return;
            e.AcceptedOperation = busy ? Windows.ApplicationModel.DataTransfer.DataPackageOperation.None : Windows.ApplicationModel.DataTransfer.DataPackageOperation.Copy;
            e.DragUIOverride.Caption = L.T("Adicionar à seleção do ASNO");
        };
        root.Drop += async (_, e) =>
        {
            if (busy || !e.DataView.Contains(Windows.ApplicationModel.DataTransfer.StandardDataFormats.StorageItems)) return;
            var deferral = e.GetDeferral();
            try { foreach (var item in await e.DataView.GetStorageItemsAsync()) AddPath(item.Path); }
            catch (Exception failure) { notice.Title = L.T("Não foi possível adicionar a seleção"); notice.Message = L.Engine(failure.Message); notice.Severity = InfoBarSeverity.Error; }
            finally { deferral.Complete(); }
        };
        AppWindow.Closing += (_, e) => { if (busy) { e.Cancel = true; closing = true; worker.Cancel(); status.Text = L.T("Aguardando encerramento seguro da operação…"); } };
    }
    private Button Button(string title, Func<Task> action)
    {
        var button = new Button { Content = title, VerticalAlignment = VerticalAlignment.Bottom };
        button.Click += async (_, _) => await Guard(action); controls.Add(button); return button;
    }
    private void Invalidate(bool resetReview = true) { if (resetReview) reviewPaths = Array.Empty<string>(); planPath = null; apply.IsEnabled = false; status.Text = L.T("Seleção ou perfil alterado. Gere uma nova prévia."); }
    private async Task Guard(Func<Task> action)
    {
        if (busy) return;
        busy = true; foreach (var control in controls) control.IsEnabled = false;
        cancel.IsEnabled = false; progress.IsActive = false;
        try { await action(); }
        catch (Exception error) { notice.Title = L.T("A operação precisa de atenção"); notice.Message = L.Engine(error.Message); notice.Severity = InfoBarSeverity.Error; }
        finally
        {
            busy = false; foreach (var control in controls) control.IsEnabled = true;
            apply.IsEnabled = planPath != null; cancel.IsEnabled = false; progress.IsActive = false;
            if (closing) Close();
        }
    }
    private async Task Initialize()
    {
        var catalog = (await worker.RunAsync("profile", "catalog")).AsArray();
        profiles.ItemsSource = catalog.Select(item => new ProfileChoice(item!["profile"]!.DeepClone().AsObject(), item["builtin"]!.GetValue<bool>())).ToList();
        profiles.SelectedIndex = 0;
        int source = Array.IndexOf(arguments, "--selection-file");
        if (!startupSelectionConsumed && source >= 0 && source + 1 < arguments.Length && testPaths.Count == 0)
        {
            var info = new FileInfo(arguments[source + 1]);
            if (info.Length > 16 * 1024 * 1024) throw new InvalidOperationException(L.T("Seleção excede o limite."));
            var document = JsonNode.Parse(await File.ReadAllTextAsync(info.FullName))!;
            foreach (var path in document["paths"]!.AsArray()) AddPath(path!.GetValue<string>());
            if (document["profile"] is JsonObject reference)
            {
                var choice = ((IEnumerable<ProfileChoice>)profiles.ItemsSource).FirstOrDefault(p => p.Profile["id"]!.ToString() == reference["id"]!.ToString() && p.Profile["revision"]!.ToString() == reference["revision"]!.ToString() && p.Builtin == (reference["builtin"]?.GetValue<bool>() ?? false));
                if (choice == null) throw new InvalidOperationException(L.T("A revisão de perfil solicitada pelo menu não está disponível."));
                profiles.SelectedItem = choice;
            }
        }
        if (!startupSelectionConsumed) foreach (var path in testPaths) AddPath(path);
        startupSelectionConsumed = true;
        notice.Message = L.T("Escolha um perfil, gere a prévia e confira cada alteração antes de aplicar.");
    }
    private void AddPath(string path) { path = Path.GetFullPath(path); if (!selection.Contains(path, StringComparer.OrdinalIgnoreCase)) selection.Add(path); Invalidate(); }
    private async Task AddFiles()
    {
        var picker = new FileOpenPicker(); picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        foreach (var file in await picker.PickMultipleFilesAsync()) AddPath(file.Path);
    }
    private async Task AddFolder()
    {
        var picker = new FolderPicker(); picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        if (await picker.PickSingleFolderAsync() is { } folder) AddPath(folder.Path);
    }
    private async Task GeneratePlan()
    {
        if (selection.Count == 0) throw new InvalidOperationException(L.T("Adicione ao menos um arquivo ou pasta."));
        Invalidate(false);
        var selected = worker.WriteRequest(new JsonObject { ["paths"] = new JsonArray(selection.Select(p => (JsonNode?)JsonValue.Create(p)).ToArray()) });
        var configuration = worker.WriteRequest(profile, "profile");
        var output = Path.Combine(worker.RequestDirectory, $"plan-{Guid.NewGuid():N}.json");
        var exclusions = worker.WriteRequest(new JsonArray(excludedEntries.Select(p => (JsonNode?)JsonValue.Create(p)).ToArray()), "exclusions");
        var arguments = new List<string> { "plan", "--selection-file", selected, "--profile", configuration, "--output", output, "--exclude-file", exclusions };
        if (reviewAnalysis.IsChecked == true) arguments.Add("--review-analysis");
        if (reviewPaths.Length > 0) { arguments.Add("--review-file"); arguments.Add(worker.WriteRequest(new JsonArray(reviewPaths.Select(p => (JsonNode?)JsonValue.Create(p)).ToArray()), "review")); }
        await worker.RunAsync(arguments.ToArray());
        plan = JsonNode.Parse(await File.ReadAllTextAsync(output))!.AsObject();
        preview.ItemsSource = plan["entries"]!.AsArray().Select(item => new PreviewRow { Original = Path.GetFileName(item!["source"]!.ToString()), Proposed = item["name"]!.ToString(), Action = item["review_group"] != null ? L.T("Isolar para revisão") : TranslateAction(item["action"]!.ToString()), Reason = L.Engine(item["reason"]?.ToString() ?? ""), Entry = item.AsObject() }).ToList();
        planPath = output;
        notice.Title = L.F("{0} itens · {1} candidatos a duplicata · {2} textos semelhantes", plan["entries"]!.AsArray().Count, plan["duplicates"]!.AsArray().Count, plan["content_similarities"]!.AsArray().Count);
        notice.Message = plan["warnings"]!.AsArray().Count == 0 ? L.T("Confira os nomes, ações e motivos antes de aplicar.") : string.Join(Environment.NewLine, plan["warnings"]!.AsArray().Select(w => L.Engine(w?["reason"]?.ToString() ?? w?.ToString() ?? "")));
        notice.Severity = plan["warnings"]!.AsArray().Count > 0 ? InfoBarSeverity.Warning : InfoBarSeverity.Success;
        status.Text = L.F("Prévia pronta · {0} grupos de revisão. Dê duplo clique para conferir caminhos e etapas.", plan["review_groups"]?.AsArray().Count ?? 0);
    }
    private async Task ApplyPlan()
    {
        if (planPath == null) return;
        var dialog = new ContentDialog { XamlRoot = ((FrameworkElement)Content).XamlRoot, Title = L.T("Aplicar estas alterações?"), Content = L.F("O plano contém {0} itens e {1} etapas. Confira nomes e ações na prévia. Itens marcados para descarte vão para quarentena; não há exclusão permanente.", plan["entries"]!.AsArray().Count, plan["steps"]!.AsArray().Count), PrimaryButtonText = L.T("Aplicar plano revisado"), CloseButtonText = "Voltar", DefaultButton = ContentDialogButton.Close };
        if (await dialog.ShowAsync() != ContentDialogResult.Primary) return;
        var path = planPath; planPath = null;
        await worker.RunAsync("apply", "--plan", path, "--approve-plan", plan["digest"]!.ToString());
        notice.Title = L.T("Plano aplicado"); notice.Message = L.T("Consulte o histórico para ver o relatório ou restaurar a operação."); notice.Severity = InfoBarSeverity.Success;
        status.Text = L.T("Operação concluída. Gere outra prévia para continuar ou abra o histórico para restaurar.");
    }
    private async Task ConfigureNames()
    {
        var editor = new ProfileEditor(((FrameworkElement)Content).XamlRoot, profile);
        if (await editor.ShowAsync() != ContentDialogResult.Primary || editor.SavedProfile is not { } updated) return;
        var catalog = (await worker.RunAsync("profile", "catalog")).AsArray();
        updated["revision"] = catalog.Where(p => p!["profile"]!["id"]!.ToString() == updated["id"]!.ToString()).Select(p => p!["profile"]!["revision"]!.GetValue<int>()).DefaultIfEmpty(0).Max() + 1;
        await worker.RunAsync("profile", "import", worker.WriteRequest(updated, "profile"));
        await Initialize();
        profiles.SelectedItem = ((IEnumerable<ProfileChoice>)profiles.ItemsSource).First(p => !p.Builtin && p.Profile["id"]!.ToString() == updated["id"]!.ToString() && p.Profile["revision"]!.ToString() == updated["revision"]!.ToString());
        notice.Title = L.F("Perfil salvo como revisão {0}", updated["revision"]);
        notice.Message = L.T("Os favoritos do Explorer mantêm as revisões escolhidas. Abra Menu do Explorer para atualizá-los.");
        notice.Severity = InfoBarSeverity.Success;
    }
    private async Task ImportProfile()
    {
        var picker = new FileOpenPicker(); picker.FileTypeFilter.Add(".json");
        WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        if (await picker.PickSingleFileAsync() is not { } file) return;
        using var stream = new FileStream(file.Path, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (stream.Length > 1024 * 1024) throw new InvalidOperationException(L.T("O perfil deve ter no máximo 1 MiB."));
        var bytes = new byte[checked((int)stream.Length)]; await stream.ReadExactlyAsync(bytes);
        var document = JsonNode.Parse(new System.Text.UTF8Encoding(false, true).GetString(bytes), documentOptions: new System.Text.Json.JsonDocumentOptions { MaxDepth = 32 })!.AsObject();
        var imported = NativeCore.Profile("validate", document)["profile"]!.AsObject();
        await worker.RunAsync("profile", "import", worker.WriteRequest(imported, "profile-import"));
        await Initialize();
        profiles.SelectedItem = ((IEnumerable<ProfileChoice>)profiles.ItemsSource).First(p => !p.Builtin && p.Profile["id"]!.ToString() == imported["id"]!.ToString() && p.Profile["revision"]!.ToString() == imported["revision"]!.ToString());
        notice.Title = L.T("Perfil importado e validado"); notice.Message = L.T("A importação preserva a revisão e não transfere autorizações de execução."); notice.Severity = InfoBarSeverity.Success;
    }
    private async Task ExportProfile()
    {
        NativeCore.Profile("validate", profile);
        var picker = new FileSavePicker { SuggestedFileName = profile["id"]!.ToString() + "-r" + profile["revision"] };
        picker.FileTypeChoices.Add(L.T("Perfil ASNO"), new List<string> { ".json" });
        WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        if (await picker.PickSaveFileAsync() is not { } file) return;
        await Windows.Storage.FileIO.WriteTextAsync(file, NativeCore.Serialize(profile));
        notice.Title = L.T("Perfil exportado"); notice.Message = file.Path; notice.Severity = InfoBarSeverity.Success;
    }
    private async Task History()
    {
        Invalidate();
        var dialog = new HistoryDialog(((FrameworkElement)Content).XamlRoot, worker);
        await dialog.ShowAsync();
        if (!dialog.Restored) return;
        preview.ItemsSource = null;
        notice.Title = L.T("Operação restaurada");
        notice.Message = L.T("Os caminhos foram recuperados. Gere uma nova prévia antes de continuar.");
        notice.Severity = InfoBarSeverity.Success;
        status.Text = L.T("Restauração concluída. O histórico mantém o registro da operação.");
    }
    private async Task ChooseLanguage()
    {
        var language = new ComboBox { Header = "Language / Idioma", ItemsSource = new[] { L.T("Automático (Windows)"), "Português (Brasil)", "English" }, SelectedIndex = L.Preference == "pt-BR" ? 1 : L.Preference == "en" ? 2 : 0, HorizontalAlignment = HorizontalAlignment.Stretch };
        var body = new StackPanel { Spacing = 12 };
        body.Children.Add(language);
        body.Children.Add(new TextBlock { Text = L.T("O novo idioma será usado ao reabrir o aplicativo. Perfis, nomes e operações não são alterados."), TextWrapping = TextWrapping.Wrap });
        var dialog = new ContentDialog { XamlRoot = ((FrameworkElement)Content).XamlRoot, Title = "Language / Idioma", Content = body, PrimaryButtonText = L.T("Salvar"), CloseButtonText = L.T("Cancelar"), DefaultButton = ContentDialogButton.Close };
        if (await dialog.ShowAsync() == ContentDialogResult.Primary) {
            L.SavePreference(language.SelectedIndex == 1 ? "pt-BR" : language.SelectedIndex == 2 ? "en" : "auto");
            notice.Title = L.T("Idioma salvo. Reabra o aplicativo para aplicar.");
        }
    }
    private async Task ShowReviewGroups()
    {
        if (planPath == null || plan["review_analysis"]?.GetValue<bool>() != true)
            throw new InvalidOperationException(L.T("Marque Analisar grupos de revisão e gere uma prévia atualizada."));
        var dialog = new ReviewDialog(((FrameworkElement)Content).XamlRoot, plan);
        if (await dialog.ShowAsync() != ContentDialogResult.Primary) return;
        reviewPaths = dialog.ChosenPaths;
        await GeneratePlan();
        notice.Title = L.T("Isolamento preparado, ainda não executado");
        notice.Message = L.T("Confira as ações e os destinos nos detalhes. Aplicar plano exige confirmação e também executa as demais ações desta prévia.");
    }
    private async Task ShowAnalyses()
    {
        if (planPath == null) throw new InvalidOperationException(L.T("Gere uma prévia atualizada para conferir as análises."));
        var lines = new List<string> { L.T("Duplicatas candidatas") };
        foreach (var item in plan["duplicates"]!.AsArray())
            lines.Add(L.F("Preservada: {0}\nCandidata: {1}\nVerificação integral e metadados: {2}\nMotivo: {3}\n", item!["keeper"], item["candidate"], (item["compatible"]!.GetValue<bool>() ? L.T("compatíveis") : L.T("revisão necessária")), L.Engine(item["evidence"]?.ToString() ?? "")));
        if (plan["duplicates"]!.AsArray().Count == 0) lines.Add(L.T("Nenhum candidato encontrado nas análises habilitadas."));
        lines.Add(L.T("\nSemelhança dos nomes — sugestões para revisão"));
        foreach (var item in plan["similarities"]!.AsArray())
            lines.Add(L.F("{0}\n{1}\nSemelhança: {2:P1}", item!["left"], item["right"], item["score"]!.GetValue<double>()) + (item["possible_sequence"]?.GetValue<bool>() == true ? L.T(" · possível sequência numérica") : "") + "\n");
        lines.Add(L.T("\nSemelhança de texto — não comprova duplicidade binária"));
        foreach (var item in plan["content_similarities"]!.AsArray())
            lines.Add(L.F("{0}\n{1}\nSemelhança: {2:P1}\nRepresentação: {3}\n", item!["left"], item["right"], item["score"]!.GetValue<double>(), L.Engine(item["representation"]?.ToString() ?? "")));
        lines.Add(L.T("\nLimites e avisos"));
        foreach (var item in plan["warnings"]!.AsArray()) lines.Add(L.Engine(item?["reason"]?.ToString() ?? item?.ToString() ?? ""));
        await ShowText(L.T("Análises desta prévia"), string.Join(Environment.NewLine, lines));
    }
    private async Task ExplorerMenu() => await new ExplorerDialog(((FrameworkElement)Content).XamlRoot, worker, (await worker.RunAsync("profile", "catalog")).AsArray()).ShowAsync();
    private static string TranslateAction(string value) => value switch { "rename" => L.T("Renomear"), "keep" => L.T("Preservar"), "quarantine" => L.T("Enviar à quarentena"), "skip" => L.T("Ignorar"), _ => value };
    private async Task ShowDecision(JsonObject entry)
    {
        var lines = new List<string> { L.T("Origem: ") + entry["source"], L.T("Nome proposto: ") + entry["name"], L.T("Ação: ") + TranslateAction(entry["action"]!.ToString()), L.T("Motivo: ") + L.Engine(entry["reason"]?.ToString() ?? ""), "", L.T("Transformações na ordem executada:") };
        if (entry["quarantine_path"] != null) lines.Add(L.T("Destino de isolamento/quarentena: ") + entry["quarantine_path"]);
        foreach (var trace in entry["trace"]!.AsArray())
            lines.Add($"{ProfileEditor.RuleTitle(new JsonObject { ["id"] = trace!["rule"]!.DeepClone() })}: {trace["before"]} → {trace["after"]}");
        foreach (var duplicate in entry["duplicate_evidence"]!.AsArray())
            lines.Add(L.F("\nCópia preservada: {0}\nCandidata: {1}\nEvidência: {2}", duplicate!["keeper"], duplicate["candidate"], L.Engine(duplicate["evidence"]?.ToString() ?? "")));
        foreach (var similar in entry["similarity_evidence"]!.AsArray())
            lines.Add(L.F("\nSemelhança apenas para revisão: {0} ↔ {1}\nScore da métrica {2}: {3:P1}", similar!["left"], similar["right"], similar["metric"], similar["score"]!.GetValue<double>()));
        await ShowText(L.T("Decisão para este item"), string.Join(Environment.NewLine, lines));
    }
    private async Task ShowText(string title, string text) => await new ContentDialog { XamlRoot = ((FrameworkElement)Content).XamlRoot, Title = title, Content = new ScrollViewer { Content = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true }, MaxHeight = 520 }, CloseButtonText = L.T("Fechar") }.ShowAsync();
}
