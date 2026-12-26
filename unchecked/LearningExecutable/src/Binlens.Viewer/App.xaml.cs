// 第48章 起動処理
using System.Windows;

namespace Binlens.Viewer;

public partial class App : Application
{
    private void OnStartup(object sender, StartupEventArgs e)
    {
        var window = new MainWindow();
        window.Show();
        if (e.Args.Length > 0) window.Open(e.Args[0]);
    }
}
