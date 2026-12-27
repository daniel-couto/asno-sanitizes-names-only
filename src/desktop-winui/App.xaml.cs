using Microsoft.UI.Xaml;
namespace ASNO.Desktop;
public partial class App : Application
{
    private MainWindow? window;
    public App() { InitializeComponent(); }
    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        var arguments = Environment.GetCommandLineArgs().Skip(1).ToArray();
        string state = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ASNO");
        int stateIndex = Array.IndexOf(arguments, "--state");
        if (stateIndex >= 0 && stateIndex + 1 < arguments.Length) state = Path.GetFullPath(arguments[stateIndex + 1]);
        int languageIndex = Array.IndexOf(arguments, "--language");
        L.Initialize(state, languageIndex >= 0 && languageIndex + 1 < arguments.Length ? arguments[languageIndex + 1] : null);
        window = new MainWindow(arguments);
        window.Activate();
    }
}
