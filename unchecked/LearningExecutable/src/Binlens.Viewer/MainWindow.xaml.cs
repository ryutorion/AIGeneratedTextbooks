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
