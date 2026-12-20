; Dialog shortcuts use the same button actions as a mouse release.
%macro ShortcutButton 2
    cmp dh,%1
    jne %%next
    mov byte[GUICBHold],%2
    jmp ProcessMouseButtons.activate
%%next:
%endmacro

%ifdef ZSNES_137N
GUIAboutKeys:
    and dh,0DFh
    cmp dh,'S'
    jne .april
    mov ebx,SantaMode
    jmp .cycle
.april:
    cmp dh,'A'
    jne .other
    mov ebx,AprilMode
.cycle:
    inc byte[ebx]
    cmp byte[ebx],3
    jb .update
    mov byte[ebx],0
.update:
    jmp DisplayGUIAboutClick.applyholiday
.other:
%ifdef PUBLIC_SELECTOR
    cmp dh,'R'
    jne .buttons
    xor byte[RomTransfer],1
    ret
.buttons:
%endif
%ifdef ZSNES_139N
    ShortcutButton 'E',AboutCryptoButton
    ShortcutButton 'C',AboutConnectionButton
%endif
    ret
%endif

%ifdef ZSNES_139N
%macro CryptoKey 3
    cmp dh,%1
    jne %%next
    push dword %3
    push dword %2
    push dword 0
    call NetCryptoSelect
    add esp,12
    ret
%%next:
%endmacro

GUICryptoKeys:
    and dh,0DFh
    CryptoKey 'O',0,0
    CryptoKey 'A',0,1
    CryptoKey 'D',0,2
    CryptoKey 'F',1,-1
    CryptoKey 'Z',2,-1
    CryptoKey 'V',3,-1
    ShortcutButton 'K',CryptoAlgorithmsButton
%ifdef __MSDOS__
    CryptoKey 'R',8,-1
%else
    CryptoKey 'C',8,-1
%endif
    CryptoKey 'M',4,0
    CryptoKey 'W',4,1
    CryptoKey 'N',4,2
    ShortcutButton 'L',CryptoDownloadButton
    ret

GUIAlgorithmRow dd 0
GUIAlgorithmKeys:
    cmp dh,'1'
    jb .arrows
    cmp dh,'9'
    ja .arrows
    movzx eax,dh
    sub eax,'1'
    mov [GUIAlgorithmRow],eax
    ret
.arrows:
%ifdef __LINUX__
    cmp al,90
    je .up
    cmp al,96
    je .down
%endif
    cmp al,72
    je .up
    cmp al,80
    je .down
    and dh,0DFh
    mov ebx,[GUIAlgorithmRow]
    xor eax,eax
    cmp dh,'A'
    je .set
    inc eax
    cmp dh,'P'
    je .set
    inc eax
    cmp dh,'D'
    jne .done
.set:
    push eax
    jmp DisplayAlgorithmsClick.apply
.up:
    cmp dword[GUIAlgorithmRow],0
    je .done
    dec dword[GUIAlgorithmRow]
    ret
.down:
    cmp dword[GUIAlgorithmRow],8
    je .done
    inc dword[GUIAlgorithmRow]
.done:
    ret
%endif

%ifdef PUBLIC_SELECTOR
GUIPublicKeys:
    and dh,0DFh
    cmp byte[ClassicLobby],0
    jne .directory
    cmp byte[PublicGameInfo],0
    je .directory
    ShortcutButton 'B',84
    ret
.directory:
    cmp byte[PublicInLobby],0
    je .done
    cmp byte[PublicDirectory],0
    je .done
    cmp byte[PublicWaiting],0
    jne .servers
    ShortcutButton 'W',81
    jmp .actions
.servers:
    ShortcutButton 'S',81
.actions:
    ShortcutButton 'C',80
    ShortcutButton 'R',82
    ShortcutButton 'L',27
    ret
.done:
    ret
%endif
