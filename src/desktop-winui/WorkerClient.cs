using System.Diagnostics;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace ASNO.Desktop;
internal sealed class WorkerClient
{
    public string StateDirectory { get; }
    public string RequestDirectory => Path.Combine(StateDirectory, "requests");
    public bool IsRunning { get; private set; }
    private EventWaitHandle? cancellation;
    public event Action<JsonObject>? Progress;
    public event Action<bool>? RunningChanged;
    public WorkerClient(string state) { StateDirectory = Path.GetFullPath(state); }
    public string WriteRequest(JsonNode content, string prefix = "request")
    {
        var bytes = Encoding.UTF8.GetBytes(NativeCore.Serialize(content));
        if (bytes.Length > 32 * 1024 * 1024) throw new InvalidOperationException(L.T("Solicitação muito grande."));
        Directory.CreateDirectory(RequestDirectory);
        var path = Path.Combine(RequestDirectory, $"{prefix}-{Guid.NewGuid():N}.json");
        using var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        stream.Write(bytes); stream.Flush(true);
        return path;
    }
    public void Cancel() => cancellation?.Set();
    private async Task<(string Text, bool Exceeded)> ReadOutputAsync(StreamReader source)
    {
        var output = new StringBuilder(); var buffer = new char[8192]; bool exceeded = false;
        while (await source.ReadAsync(buffer.AsMemory()) is var count && count > 0)
        {
            if (output.Length + count > 48 * 1024 * 1024) { exceeded = true; Cancel(); }
            if (!exceeded) output.Append(buffer, 0, count);
            // Continue draining the pipe while cooperative cancellation reaches a safe point.
        }
        return (output.ToString(), exceeded);
    }
    public async Task<JsonNode> RunAsync(params string[] arguments)
    {
        if (IsRunning) throw new InvalidOperationException(L.T("Aguarde a operação em andamento."));
        var eventName = $"Local\\ASNO.Cancel.{Guid.NewGuid():N}";
        using var signal = new EventWaitHandle(false, EventResetMode.ManualReset, eventName);
        cancellation = signal;
        var start = new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory, "asno.exe"))
        {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
            RedirectStandardError = true, StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8,
            WorkingDirectory = AppContext.BaseDirectory
        };
        foreach (var argument in arguments) start.ArgumentList.Add(argument);
        start.ArgumentList.Add("--state"); start.ArgumentList.Add(StateDirectory);
        start.ArgumentList.Add("--cancel-event"); start.ArgumentList.Add(eventName);
        IsRunning = true;
        try
        {
            RunningChanged?.Invoke(true);
            using var process = Process.Start(start) ?? throw new InvalidOperationException(L.T("Não foi possível iniciar o motor."));
            var output = ReadOutputAsync(process.StandardOutput);
            string? failure = null;
            while (await process.StandardError.ReadLineAsync() is { } line)
            {
                try
                {
                    var item = JsonNode.Parse(line)?.AsObject();
                    if (item == null) continue;
                    if (item["error"] != null) failure = item["message"]?.ToString() ?? item["error"]!.ToString();
                    else Progress?.Invoke(item);
                }
                catch (JsonException) { failure = line.Length > 2000 ? line[..2000] : line; }
            }
            await process.WaitForExitAsync();
            var captured = await output;
            if (captured.Exceeded) throw new InvalidOperationException(L.T("Resposta do motor excedeu o limite. O cancelamento foi solicitado sem interromper uma mutação à força."));
            var text = captured.Text;
            if (process.ExitCode != 0) throw new InvalidOperationException(failure ?? L.F("A operação terminou com código {0}. Consulte o histórico antes de tentar novamente.", process.ExitCode));
            return JsonNode.Parse(text, documentOptions: new JsonDocumentOptions { MaxDepth = 32 })
                ?? throw new InvalidOperationException(L.T("Resposta vazia do motor."));
        }
        finally { cancellation = null; IsRunning = false; RunningChanged?.Invoke(false); }
    }
}
