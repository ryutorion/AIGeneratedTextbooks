; greeting の定義がなければ、代わりに default_greeting を使う（弱い外部シンボル）
EXTERN greeting (default_greeting):PROC

.code
default_greeting PROC
    mov eax, 42
    ret
default_greeting ENDP

entry PROC
    sub rsp, 28h
    call greeting
    add rsp, 28h
    ret
entry ENDP
END
