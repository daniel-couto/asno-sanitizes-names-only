using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using System.Text.Json.Nodes;

namespace ASNO.Desktop;
internal sealed class HistoryDialog : ContentDialog
{
    private sealed record Operation(string Id, string State, string Created)
    {
        public override string ToString() => $"{Created} · {StateLabel(State)} · {Id}";
    }
    private readonly WorkerClient worker;
    private readonly ListView operations = new() { MaxHeight = 220, SelectionMode = ListViewSelectionMode.Single };
    private readonly TextBlock details = new() { TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true };
    private readonly InfoBar message = new() { IsOpen = true, IsClosable = false, Title = L.T("Selecione uma operação.") };
    private readonly Button report = new() { Content = L.T("Ver relatório"), IsEnabled = false };
    private string? approvedOperation;
    private bool loading;
    public bool Restored { get; private set; }
    public HistoryDialog(XamlRoot root, WorkerClient worker)
    {
        this.worker = worker; XamlRoot = root; Title = L.T("Histórico e restauração");
        CloseButtonText = L.T("Fechar"); PrimaryButtonText = L.T("Conferir restauração"); IsPrimaryButtonEnabled = false;
        DefaultButton = ContentDialogButton.Close; Resources["ContentDialogMaxWidth"] = 1000d;
        Closing += (_, args) => { if (loading) args.Cancel = true; };
        var body = new StackPanel { Spacing = 12 };
        body.Children.Add(message); body.Children.Add(operations); body.Children.Add(report);
        body.Children.Add(new ScrollViewer { Content = details, MaxHeight = 280 }); Content = body;
        Loaded += async (_, _) =>
        {
            if (operations.Items.Count != 0 || loading) return;
            loading = true;
            try
            {
                foreach (var item in (await worker.RunAsync("history", "list")).AsArray())
                    operations.Items.Add(new Operation(item!["id"]!.ToString(), item["state"]!.ToString(), item["created"]!.ToString()));
                if (operations.Items.Count == 0) message.Title = L.T("Ainda não há operações neste histórico.");
            }
            catch (Exception failure) { Fail(failure); }
            finally { loading = false; }
        };
        operations.SelectionChanged += (_, _) =>
        {
            approvedOperation = null; PrimaryButtonText = L.T("Conferir restauração"); details.Text = "";
            report.IsEnabled = operations.SelectedItem is Operation;
            IsPrimaryButtonEnabled = operations.SelectedItem is Operation op && op.State != "planned" && op.State != "recovered";
            message.Title = operations.SelectedItem is Operation selected ? StateLabel(selected.State) : L.T("Selecione uma operação.");
            message.Message = L.T("O relatório diferencia o plano das alterações efetivamente realizadas. A restauração tem prévia e verifica conflitos novamente.");
        };
        report.Click += async (_, _) =>
        {
            if (loading || operations.SelectedItem is not Operation selected) return;
            loading = true; SetControls(false);
            try { var value = await worker.RunAsync("operation", "--id", selected.Id); details.Text = ReportView.Render(value); }
            catch (Exception failure) { Fail(failure); }
            finally { loading = false; SetControls(true); }
        };
        PrimaryButtonClick += async (_, args) =>
        {
            args.Cancel = true;
            if (loading || operations.SelectedItem is not Operation selected) return;
            var deferral = args.GetDeferral(); loading = true; SetControls(false);
            try
            {
                if (approvedOperation == selected.Id)
                {
                    await worker.RunAsync("recover", "--operation", selected.Id, "--apply"); Restored = true; args.Cancel = false;
                }
                else
                {
                    var value = await worker.RunAsync("recover", "--operation", selected.Id, "--preview");
                    var conflicts = value["conflicts"]!.AsArray();
                    details.Text = string.Join(Environment.NewLine, value["steps"]!.AsArray().Select(s => $"{s!["source"]} → {s["destination"]}"));
                    if (conflicts.Count > 0)
                    {
                        approvedOperation = null; message.Severity = InfoBarSeverity.Error;
                        message.Title = L.T("A restauração precisa de revisão");
                        message.Message = string.Join(Environment.NewLine, conflicts.Select(c => $"{c!["path"]}: {L.Engine(c["reason"]?.ToString() ?? "")}"));
                    }
                    else if (value["steps"]!.AsArray().Count == 0)
                    {
                        approvedOperation = null; message.Title = L.T("Não há etapas pendentes para restaurar.");
                    }
                    else
                    {
                        approvedOperation = selected.Id; PrimaryButtonText = L.T("Restaurar estas alterações");
                        message.Severity = InfoBarSeverity.Warning; message.Title = L.T("Confira os caminhos da restauração");
                        message.Message = L.T("O diário pode incluir etapas temporárias. Arquivos novos nos destinos não serão sobrescritos. A confirmação abaixo executa esta restauração.");
                    }
                }
            }
            catch (Exception failure) { approvedOperation = null; PrimaryButtonText = L.T("Conferir restauração"); Fail(failure); }
            finally { loading = false; SetControls(true); deferral.Complete(); }
        };
    }
    private void SetControls(bool enabled)
    {
        operations.IsEnabled = enabled; report.IsEnabled = enabled && operations.SelectedItem != null;
        IsPrimaryButtonEnabled = enabled && operations.SelectedItem is Operation op && op.State != "planned" && op.State != "recovered";
        IsSecondaryButtonEnabled = enabled;
    }
    private void Fail(Exception failure) { message.Title = L.T("Não foi possível concluir"); message.Message = L.Engine(failure.Message); message.Severity = InfoBarSeverity.Error; }
    private static string StateLabel(string value) => value switch
    {
        "planned" => L.T("Prévia ainda não aplicada"), "completed" => L.T("Concluída"), "recovered" => L.T("Restaurada"),
        "applying" => L.T("Aplicação iniciada"), "recovering" => L.T("Restauração iniciada"), "recovery_required" => L.T("Recuperação necessária"),
        "cancelled" => L.T("Cancelada"), "failed" => L.T("Falhou"), _ => value
    };
}
