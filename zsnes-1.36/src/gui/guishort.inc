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
    ShortcutButton 'M',AboutNOptsButton
%ifdef ZSNES_139N
    ShortcutButton 'E',AboutCryptoButton
    ShortcutButton 'C',AboutConnectionButton
%endif
    ret

; ZSNES-N options window: the underlined letters.
%macro NOptsToggle 2
    cmp dh,%1
    jne %%next
    xor byte[%2],1
    ret
%%next:
%endmacro

%macro NOptsChoose 3
    cmp dh,%1
    jne %%next
    mov byte[%2],%3
    ret
%%next:
%endmacro

GUINOptsKeys:
    and dh,0DFh
    cmp dh,'S'
    jne .april
    mov ebx,SantaMode
    jmp .cycle
.april:
    cmp dh,'F'
    jne .other
    mov ebx,AprilMode
.cycle:
    inc byte[ebx]
    cmp byte[ebx],3
    jb .update
    mov byte[ebx],0
.update:
    call UpdateSeasonalTitle
    and al,1
    mov [OkaySC],al
    ret
.other:
%ifdef PUBLIC_SELECTOR
    NOptsToggle 'R',RomTransfer
%endif
%ifdef MULTI_REMOTE
    NOptsToggle 'I',NOptShowInternet
    NOptsToggle 'M',NOptShowModem
    NOptsToggle 'X',NOptShowIPX
%endif
%ifdef __WIN32__
    NOptsToggle 'D',NOptNoDirectX
%endif
%ifdef __MSDOS__
    NOptsToggle 'A',NOptNoSoundDetect
%endif
    NOptsToggle 'V',NOptPadNavNoKeys
    NOptsToggle 'U',NOptPadMouseNoKeys
    NOptsChoose 'N',NOptPadMode,1
    NOptsChoose 'O',NOptPadMode,2
    NOptsChoose 'B',NOptPadMode,0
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

%ifdef SOUND_CFG_WINDOW
; 1-6 cycle the settings, D = DETECT, R = the reset button.
GUISoundCfgKeys:
    cmp dh,'1'
    jb .letters
    cmp dh,'6'
    ja .letters
    movzx ecx,dh
    sub ecx,'1'
    pushad
    call SndCfgRows
    mov [SoundCfgRowCount],eax
    popad
    cmp ecx,[SoundCfgRowCount]
    jae .done
    pushad
    push ecx
    call SndCfgCycle
    add esp,4
    popad
    ret
.letters:
    and dh,0DFh
    ShortcutButton 'D',SoundDetectButton
    cmp dh,'R'
    jne .done
    pushad
    call SndCfgResetLabel
    mov [GUITemp],eax
    popad
    mov eax,[GUITemp]
    cmp byte[eax],0
    je .done
    mov byte[GUICBHold],SoundResetButton
    jmp ProcessMouseButtons.activate
.done:
    ret
%endif