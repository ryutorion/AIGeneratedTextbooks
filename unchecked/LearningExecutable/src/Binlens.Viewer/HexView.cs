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
