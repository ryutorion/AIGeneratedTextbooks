; SECTION と SECREL を使う。デバッグ情報やTLSで使う書き方。
.data
padding dq 0
target  dq 0

.code
entry proc
    mov eax, SECTIONREL target          ; .data の先頭からの距離
    ret
entry endp
end
