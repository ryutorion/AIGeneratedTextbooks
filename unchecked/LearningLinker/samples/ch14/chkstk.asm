; 大きなスタックを使う関数の先頭で、コンパイラーが呼ぶ。
; rax = これから使う大きさ。rax を含め、r10 と r11 以外のレジスターを変えてはいけない。
.code
__chkstk proc
    lea     r10, [rsp + 8]          ; 呼び出し元のスタックの先頭
    mov     r11, r10
    sub     r11, rax                ; 新しい底
next_page:
    sub     r10, 1000h              ; 1ページずつ下りて、
    cmp     r10, r11
    jbe     last_page
    test    byte ptr [r10], 0       ; 読んで触れる
    jmp     next_page
last_page:
    test    byte ptr [r11], 0
    ret
__chkstk endp
end
