# 第48章 WPFビューアーを作る

## この章の問い

項目とバイト列の対応を、どう見せればよいのでしょうか。

**片方を選んだら、もう片方が光る**ようにします。必要な情報は、第6章で決めた「値と一緒に位置を覚える」という設計のおかげで、すでにそろっています。

![項目を選ぶと、対応するバイト列が光る](図/viewer.png)

## 手で読む

画面を作る前に、2つの向きの対応を手で確かめます。

**項目からバイト列へ**は簡単です。項目は、位置と長さを持っています。

```text
> binlens pe dos samples/pe/x64/app.exe
0000003C      4    e_lfanew = 0x100 (256)
```

（出力は抜粋）

`0x3C`から4バイトを光らせれば済みます。

**バイト列から項目へ**は、少し考える必要があります。`0x3D`を含む項目は、ファイル全体、DOSヘッダー、`e_lfanew`の3つあります。見せたいのは、いちばん**狭い**`e_lfanew`です。

```text
ファイル全体  0x0 ─────────────────────────────── 終わり
DOSヘッダー   0x0 ──────────── 0x3F
e_lfanew                   0x3C ─ 0x3F
                             ↑ 0x3D
```

## 仕様を読む

この章で扱うのは、画面の設計です。WPFの基本は、次の3つだけ使います。

- **XAML**：画面の部品の配置を書くファイル。
- **イベント**：クリックなどの出来事に、処理を結びつける仕組み。
- **`FrameworkElement`**：部品を自分で描くための土台。

大きなファイルでも遅くならないように、次の2つを守ります。

1. **見えるものだけを作る**。木の子は開かれたときに作り、16進表示は画面に入る行だけを描きます。1MBのファイルは6万5千行を超えますが、一度に見えるのは数十行です。
2. **解析は別スレッドで行う**。解析中も、画面は止まりません。解析の結果は画面の部品に触れないただのデータなので、安全に受け渡せます。

## 実装する

### 段階1：すべての項目を1本の木にまとめる

**`src/Binlens.Core/Model/FileTree.cs`**

```csharp
// 第48章 ファイル全体を1本の木にまとめる
using Binlens.Core.Elf;
using Binlens.Core.MachO;
using Binlens.Core.Pe;

namespace Binlens.Core.Model;

public static class FileTree
{
    /// <summary>読み取れたすべての項目と診断を返す。未知の形式では空の木になる。</summary>
    public static (Node Root, Diagnostics Diagnostics) Build(ReadOnlyMemory<byte> data)
    {
        var (kind, reason) = FileIdentifier.Identify(data);
        var root = new Node(kind.ToString(), 0, data.Length, reason);
        var diagnostics = new Diagnostics();
        Node?[] parts = [];
        switch (kind)
        {
            case FileKind.Pe:
                var pe = new PeFile(data);
                diagnostics = pe.Diagnostics;
                parts = [pe.Dos?.Node, pe.Rich, pe.Coff?.Node, pe.Optional?.Node, pe.Directories?.Node,
                    pe.Sections?.Node, pe.Imports?.Node, pe.Exports?.Node, pe.Relocations?.Node, pe.Resources,
                    pe.Tls, pe.Unwind, pe.Debug?.Node, pe.LoadConfig?.Node, pe.Signature, pe.Cli?.Node,
                    pe.Metadata?.Node, pe.Hybrid];
                break;
            case FileKind.Elf:
                var elf = new ElfFile(data);
                diagnostics = elf.Diagnostics;
                parts = [elf.Header?.Node, elf.Segments?.Node, elf.Sections?.Node, elf.SymbolTables,
                    elf.Dynamic?.Node, elf.Hash?.Node, elf.Versions?.Node, elf.Relocations?.Node, elf.Plt, elf.Kind.Node];
                break;
            case FileKind.MachO:
                var macho = new MachOFile(data);
                diagnostics = macho.Diagnostics;
                parts = MachOParts(macho);
                break;
            case FileKind.Universal:
                var universal = new UniversalFile(data);
                diagnostics = universal.Diagnostics;
                parts = [universal.Node, .. universal.Slices.SelectMany(s => MachOParts(new MachOFile(s.View)))];
                break;
        }
        foreach (Node part in parts.OfType<Node>()) root.Add(part);
        return (root, diagnostics);
    }

    private static Node?[] MachOParts(MachOFile f) =>
        [f.Header?.Node, f.Segments?.Node, f.Symbols?.Node, f.Dylibs.Node, f.DyldInfo?.Node,
            f.ChainedFixups?.Node, f.Exports?.Node, f.CodeSignature];

    /// <summary>指定した位置を含む項目のうち、いちばん狭いものまでの道筋を返す。</summary>
    public static IReadOnlyList<Node> PathTo(Node root, long offset)
    {
        List<Node> best = [];
        long bestLength = long.MaxValue;
        var path = new List<Node>();
        Visit(root);
        return best;

        void Visit(Node node)
        {
            path.Add(node);
            // 参照先のデータは親の範囲の外にあるので、親が外れていても子を調べる。
            if (node.Length > 0 && offset >= node.Offset && offset < node.Offset + node.Length
                && node.Length <= bestLength)
            {
                bestLength = node.Length;
                best = [.. path];
            }
            foreach (Node child in node.Children) Visit(child);
            path.RemoveAt(path.Count - 1);
        }
    }
}
```

`PathTo`が、「いちばん狭い項目」を探します。注意点は、**子が親の範囲の外にあることが多い**ことです。インポートの項目の子は、離れた場所にあるDLL名です。そのため、親が外れていても子を調べます。

画面と関係のない処理なので`Binlens.Core`に置き、テストを書けるようにします。

**`src/Binlens.Tests/FileTreeTests.cs`**

```csharp
// 第48章
using Binlens.Core;
using Binlens.Core.Model;

namespace Binlens.Tests;

public class FileTreeTests
{
    [Fact]
    public void 位置からいちばん狭い項目を見つける()
    {
        var (root, _) = FileTree.Build(SampleFiles.Read("pe/x64/app.exe"));
        IReadOnlyList<Node> path = FileTree.PathTo(root, 0x3D);
        Assert.Equal("e_lfanew", path[^1].Name);
        Assert.Same(root, path[0]);
    }

    [Theory]
    [InlineData("elf/main")]
    [InlineData("macho/main")]
    public void どの形式でも木になる(string path)
    {
        var (root, diagnostics) = FileTree.Build(SampleFiles.Read(path));
        Assert.True(root.Children.Count > 5);
        Assert.Empty(diagnostics.Items);
    }
}
```

### 段階2：プロジェクトを追加する

**`src/Binlens.Viewer/Binlens.Viewer.csproj`**

```xml
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>WinExe</OutputType>
    <TargetFramework>net10.0-windows</TargetFramework>
    <UseWPF>true</UseWPF>
  </PropertyGroup>
  <ItemGroup>
    <ProjectReference Include="../Binlens.Core/Binlens.Core.csproj" />
  </ItemGroup>
</Project>
```

**`src/Binlens.slnx`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -3,3 +3,4 @@
   <Project Path="Binlens.Cli/Binlens.Cli.csproj" />
   <Project Path="Binlens.Tests/Binlens.Tests.csproj" />
+  <Project Path="Binlens.Viewer/Binlens.Viewer.csproj" />
 </Solution>
```

WPFはWindows専用なので、このプロジェクトだけ`net10.0-windows`を対象にします。

### 段階3：16進表示の部品

**`src/Binlens.Viewer/HexView.cs`**

```csharp
// 第48章 見えている行だけを描く16進表示
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;

namespace Binlens.Viewer;

/// <summary>
/// 大きなファイルでも、画面に入る数十行しか描かない。
/// 1行の構成は「オフセット8桁、16バイト分の16進、文字」。
/// </summary>
public sealed class HexView : FrameworkElement
{
    private const double FontSize = 14, LineHeight = 20;
    private const int HexColumn = 10, TextColumn = 60; // 文字数で数えた開始位置
    private static readonly Typeface Font = new("Consolas");

    private readonly ScrollBar _scroll = new() { Orientation = Orientation.Vertical };
    private byte[] _data = [];
    private long _start, _length;
    private double _charWidth = 8;

    /// <summary>バイトがクリックされたとき、その位置を知らせる。</summary>
    public event Action<long>? ByteClicked;

    public HexView()
    {
        AddVisualChild(_scroll);
        _scroll.ValueChanged += (_, _) => InvalidateVisual();
        ClipToBounds = true;
    }

    protected override int VisualChildrenCount => 1;
    protected override Visual GetVisualChild(int index) => _scroll;

    private int VisibleLines => Math.Max(1, (int)(ActualHeight / LineHeight));

    public void Load(byte[] data)
    {
        _data = data;
        (_start, _length) = (0, 0);
        UpdateScroll();
        _scroll.Value = 0;
        InvalidateVisual();
    }

    /// <summary>範囲を光らせ、見えていなければそこまで移動する。</summary>
    public void Highlight(long start, long length)
    {
        (_start, _length) = (start, length);
        long line = start / 16, top = (long)_scroll.Value;
        if (length > 0 && (line < top || line >= top + VisibleLines)) _scroll.Value = Math.Max(0, line - 2);
        InvalidateVisual();
    }

    private void UpdateScroll()
    {
        _scroll.Maximum = Math.Max(0, (_data.Length + 15) / 16 - VisibleLines);
        _scroll.ViewportSize = _scroll.LargeChange = VisibleLines;
    }

    protected override Size MeasureOverride(Size available)
    {
        _scroll.Measure(available);
        return new Size(double.IsInfinity(available.Width) ? 640 : available.Width,
            double.IsInfinity(available.Height) ? 400 : available.Height);
    }

    protected override Size ArrangeOverride(Size size)
    {
        double width = _scroll.DesiredSize.Width;
        _scroll.Arrange(new Rect(Math.Max(0, size.Width - width), 0, width, size.Height));
        UpdateScroll();
        return size;
    }

    private FormattedText Text(string text, Brush brush) => new(text, CultureInfo.InvariantCulture,
        FlowDirection.LeftToRight, Font, FontSize, brush, VisualTreeHelper.GetDpi(this).PixelsPerDip);

    /// <summary>行内のi番目のバイトの、16進表示の左端（文字数）。8バイト目の前に空白を1つ挟む。</summary>
    private static int HexAt(int i) => HexColumn + i * 3 + (i >= 8 ? 1 : 0);

    protected override void OnRender(DrawingContext dc)
    {
        dc.DrawRectangle(Brushes.White, null, new Rect(RenderSize)); // 背景がないとクリックを受け取れない
        _charWidth = Text("0", Brushes.Black).Width;
        long top = (long)_scroll.Value;
        for (int row = 0; row <= VisibleLines; row++)
        {
            long offset = (top + row) * 16;
            if (offset >= _data.Length) break;
            int count = (int)Math.Min(16, _data.Length - offset);
            double y = row * LineHeight;
            for (int i = 0; i < count; i++)
            {
                if (offset + i < _start || offset + i >= _start + _length) continue;
                dc.DrawRectangle(Brushes.Gold, null, new Rect(HexAt(i) * _charWidth, y, _charWidth * 2, LineHeight));
                dc.DrawRectangle(Brushes.Gold, null, new Rect((TextColumn + i) * _charWidth, y, _charWidth, LineHeight));
            }
            ReadOnlySpan<byte> bytes = _data.AsSpan((int)offset, count);
            dc.DrawText(Text(Core.HexDump.FormatLine(offset, bytes), Brushes.Black), new Point(0, y));
        }
    }

    protected override void OnMouseWheel(MouseWheelEventArgs e) => _scroll.Value -= e.Delta / 40;

    protected override void OnMouseLeftButtonDown(MouseButtonEventArgs e)
    {
        Point p = e.GetPosition(this);
        int column = (int)(p.X / _charWidth);
        long line = (long)_scroll.Value + (long)(p.Y / LineHeight);
        for (int i = 0; i < 16; i++)
        {
            bool hit = column >= HexAt(i) && column < HexAt(i) + 2 || column == TextColumn + i;
            if (hit && line * 16 + i < _data.Length) ByteClicked?.Invoke(line * 16 + i);
        }
    }
}
```

### 段階4：画面

**`src/Binlens.Viewer/MainWindow.xaml`**

```xml
<Window x:Class="Binlens.Viewer.MainWindow"
        xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        xmlns:local="clr-namespace:Binlens.Viewer"
        Title="binlens" Width="1200" Height="760" AllowDrop="True" Drop="OnDrop">
    <DockPanel>
        <ToolBar DockPanel.Dock="Top">
            <Button Content="ファイルを開く..." Click="OnOpenClick" Padding="8,4" />
        </ToolBar>
        <TextBlock x:Name="Status" DockPanel.Dock="Bottom" Padding="8,4"
                   Text="ファイルを開くか、ここへドロップしてください" />
        <Grid>
            <Grid.ColumnDefinitions>
                <ColumnDefinition Width="*" />
                <ColumnDefinition Width="5" />
                <ColumnDefinition Width="680" />
            </Grid.ColumnDefinitions>
            <Grid.RowDefinitions>
                <RowDefinition Height="*" />
                <RowDefinition Height="Auto" MaxHeight="140" />
            </Grid.RowDefinitions>
            <TreeView x:Name="Tree" SelectedItemChanged="OnSelected"
                      VirtualizingStackPanel.IsVirtualizing="True"
                      VirtualizingStackPanel.VirtualizationMode="Recycling" />
            <GridSplitter Grid.Column="1" HorizontalAlignment="Stretch" />
            <local:HexView x:Name="Hex" Grid.Column="2" />
            <ListBox x:Name="Problems" Grid.Row="1" Grid.ColumnSpan="3" SelectionChanged="OnProblemSelected" />
        </Grid>
    </DockPanel>
</Window>
```

**`src/Binlens.Viewer/MainWindow.xaml.cs`**

```csharp
// 第48章 項目の木と16進表示を結びつける
using System.IO;
using System.Windows;
using System.Windows.Controls;
using Binlens.Core;
using Binlens.Core.Model;
using Microsoft.Win32;

namespace Binlens.Viewer;

public partial class MainWindow : Window
{
    private Node? _root;

    public MainWindow()
    {
        InitializeComponent();
        Hex.ByteClicked += SelectAt;
    }

    public async void Open(string path)
    {
        try
        {
            Status.Text = $"{path} を読んでいます...";
            byte[] data = await File.ReadAllBytesAsync(path);
            // 解析は別スレッドで行い、画面を止めない。結果はUIに触れないただのデータ。
            var (root, diagnostics) = await Task.Run(() => FileTree.Build(data));
            _root = root;
            Hex.Load(data);
            Tree.Items.Clear();
            TreeViewItem top = CreateItem(root);
            Tree.Items.Add(top);
            top.IsExpanded = true;
            Problems.ItemsSource = diagnostics.Items;
            Status.Text = $"{Path.GetFileName(path)}  {data.Length:N0}バイト  診断 {diagnostics.Items.Count}件";
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            Status.Text = $"開けませんでした: {e.Message}";
        }
    }

    /// <summary>子は、開かれたときに初めて作る。項目が何万個あっても起動が遅くならない。</summary>
    private static TreeViewItem CreateItem(Node node)
    {
        var item = new TreeViewItem
        {
            Header = node.Value.Length > 0 ? $"{node.Name} = {node.Value}" : node.Name,
            Tag = node,
        };
        if (node.Children.Count == 0) return item;
        item.Items.Add(null); // 開く印を出すための仮の子
        item.Expanded += (_, _) => Populate(item);
        return item;
    }

    private static void Populate(TreeViewItem item)
    {
        if (item.Items.Count != 1 || item.Items[0] is not null) return;
        item.Items.Clear();
        foreach (Node child in ((Node)item.Tag).Children) item.Items.Add(CreateItem(child));
    }

    /// <summary>木 → バイト列</summary>
    private void OnSelected(object sender, RoutedPropertyChangedEventArgs<object> e)
    {
        if (e.NewValue is not TreeViewItem { Tag: Node node }) return;
        Hex.Highlight(node.Offset, node.Length);
        Status.Text = node.Length > 0
            ? $"{node.Name}: 0x{node.Offset:X}から{node.Length:N0}バイト" : $"{node.Name}: ファイル上の位置を持たない項目";
    }

    /// <summary>バイト列 → 木</summary>
    private void SelectAt(long offset)
    {
        if (_root is null || Tree.Items.Count == 0) return;
        var item = (TreeViewItem)Tree.Items[0]!;
        foreach (Node node in FileTree.PathTo(_root, offset).Skip(1))
        {
            Populate(item);
            item.IsExpanded = true;
            if (item.Items.OfType<TreeViewItem>().FirstOrDefault(i => ReferenceEquals(i.Tag, node)) is not { } next) return;
            item = next;
        }
        item.IsSelected = true;
        item.BringIntoView();
    }

    private void OnProblemSelected(object sender, SelectionChangedEventArgs e)
    {
        if (Problems.SelectedItem is Diagnostic d) Hex.Highlight(d.Offset, 1);
    }

    private void OnOpenClick(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFileDialog();
        if (dialog.ShowDialog(this) == true) Open(dialog.FileName);
    }

    private void OnDrop(object sender, DragEventArgs e)
    {
        if (e.Data.GetData(DataFormats.FileDrop) is string[] { Length: > 0 } files) Open(files[0]);
    }
}
```

`Open`は`async void`です。例外を受け取る呼び出し元がいないので、起こりうる例外を中で必ず処理します。

**`src/Binlens.Viewer/App.xaml`**

```xml
<Application x:Class="Binlens.Viewer.App"
             xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
             xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
             Startup="OnStartup" />
```

**`src/Binlens.Viewer/App.xaml.cs`**

```csharp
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
```

## 確かめる

```powershell
dotnet run --project src/Binlens.Viewer -- samples/pe/x64/app.exe
```

章の最初の図が、起動した画面です。`e_lfanew`を選ぶと、右側の4バイトが光ります。

次に、右側のバイトをクリックします。`0x3D`をクリックすれば左の木で`e_lfanew`が選ばれ、`0x400`（`.text`の中のコード）をクリックすれば、ファイル全体が選ばれます。コードの1命令ずつまでは、解析していないからです。

```text
> dotnet test src/Binlens.Tests
成功: 158、失敗: 0、スキップ: 0
```

## 壊してみる

セクションの個数を0に変えたファイルを作り、コマンドで確かめてからビューアーで開きます。**予想**：RVAを変換できなくなり、多くの項目が読めず、画面の下に診断が並びます。

```powershell
.\samples\patch.ps1 samples/pe/x64/app.exe 0x106 "00 00"
```

元の値は`09 00`です。

```text
> binlens pe imports patched.bin
この情報はファイルに含まれていません
診断 [0x0] インポートディレクトリ: RVA 0xD4D8: どのセクションにも属していません
```

ビューアーで診断を選ぶと、その場所のバイト列が光ります。

## まとめ

- 位置を持つ項目の木があれば、対応の表示は難しくありません。
- バイト列からは、含む項目のうち、いちばん狭いものを選びます。
- 見えるものだけを作り、解析は別スレッドで行います。

## 演習

1. **基本**：`FileTree.PathTo`が、親の範囲の外にある子も調べるのはなぜですか。
2. **応用**：位置を入力すると、そこへ移動する機能を加えてください。
3. **発展**：現在の`PathTo`は、クリックのたびに木全体を調べます。項目が100万個ある場合に、速くする方法を考えてください。

<details>
<summary>解答例</summary>

1. 参照先のデータ（DLL名など）は、木の上では子でも、ファイル上では離れた場所にあるからです。
2. ツールバーに`TextBox`を置き、Enterキーで値を`long`に変換して、`Hex.Highlight(offset, 1)`と`SelectAt(offset)`を呼びます。
3. 項目を開始位置の順に並べた配列を一度だけ作り、二分探索で候補を絞ります。範囲が入れ子や重なりになるので、区間木という構造を使う方法もあります。

</details>

## 次の章へ

ここまでの章では、自分で思いついた壊し方だけを試してきました。思いつかない壊れ方は、機械に探させます。

## 参照した情報源

- Microsoft Learn「WPF の概要」 https://learn.microsoft.com/ja-jp/dotnet/desktop/wpf/overview/
- Microsoft Learn「コントロールのパフォーマンスの最適化」 https://learn.microsoft.com/ja-jp/dotnet/desktop/wpf/advanced/optimizing-performance-controls

## 要確認

- バイト列から木への選択は、位置を渡して処理を呼び出す形で確認しました。マウスの操作、ファイルのドロップ、「ファイルを開く」の画面は、手で操作して確かめてください。
