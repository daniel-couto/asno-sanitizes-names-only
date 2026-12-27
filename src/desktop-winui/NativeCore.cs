using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace ASNO.Desktop;
internal static class NativeCore
{
    private static readonly JsonSerializerOptions JsonOptions = new() { WriteIndented = true, MaxDepth = 32 };
    static NativeCore()
    {
        NativeLibrary.SetDllImportResolver(typeof(NativeCore).Assembly, (name, _, _) =>
            name == "ASNO.Core.dll" ? NativeLibrary.Load(Path.Combine(AppContext.BaseDirectory, name)) : IntPtr.Zero);
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct Buffer { public IntPtr Data; public nuint Size; }
    [DllImport("ASNO.Core.dll", CallingConvention = CallingConvention.Cdecl)]
    private static extern int asno_profile_v1(byte[] request, nuint size, out Buffer output);
    [DllImport("ASNO.Core.dll", CallingConvention = CallingConvention.Cdecl)]
    private static extern int asno_transform_v1(byte[] names, nuint namesSize, byte[] profile, nuint profileSize, out Buffer output);
    [DllImport("ASNO.Core.dll", CallingConvention = CallingConvention.Cdecl)]
    private static extern void asno_release_buffer_v1(ref Buffer output);
    private static JsonObject Read(int status, ref Buffer output)
    {
        try
        {
            if (output.Data == IntPtr.Zero || output.Size > 32 * 1024 * 1024)
                throw new InvalidOperationException(L.T("O motor não retornou uma resposta válida."));
            var text = Marshal.PtrToStringUTF8(output.Data, checked((int)output.Size))!;
            var document = JsonNode.Parse(text, documentOptions: new JsonDocumentOptions { MaxDepth = 32 })!.AsObject();
            if (status != 0) throw new InvalidOperationException(document["error"]?.ToString() ?? L.T("Falha na configuração."));
            return document;
        }
        finally { asno_release_buffer_v1(ref output); }
    }
    public static JsonObject Profile(string operation, JsonObject? profile = null, JsonObject? options = null)
    {
        var request = new JsonObject { ["operation"] = operation };
        if (profile != null) request["profile"] = profile.DeepClone();
        if (options != null) request["options"] = options.DeepClone();
        var input = Encoding.UTF8.GetBytes(request.ToJsonString());
        int status = asno_profile_v1(input, (nuint)input.Length, out var result);
        return Read(status, ref result);
    }
    public static JsonObject Normalize(string name, JsonObject profile)
    {
        var names = Encoding.UTF8.GetBytes(new JsonArray(new JsonObject { ["name"] = name, ["directory"] = false }).ToJsonString());
        var inputProfile = Encoding.UTF8.GetBytes(profile.ToJsonString());
        int status = asno_transform_v1(names, (nuint)names.Length, inputProfile, (nuint)inputProfile.Length, out var result);
        return Read(status, ref result)["items"]![0]!.AsObject();
    }
    public static string Serialize(JsonNode document) => document.ToJsonString(JsonOptions);
}
