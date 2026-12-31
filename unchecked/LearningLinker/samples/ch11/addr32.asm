; 4バイトの空欄に、絶対アドレスを入れる。
.data
target  dd 0
pointer dd target

.code
entry proc
    ret
entry endp
end
