; Session state. The starting mode and keyboard settings are the Misc Options ones (nopts.c);
; keep the saved JoyPad1Move checkbox binary.
%define PAD_OFF 0
%define PAD_NAV 1
%define PAD_MOUSE 2
PadMode db PAD_OFF
PadEnabled db 0
PadKeysOff db 0
PadReserved db 0
PadScrolling db 0
; Low three bits track Select, Start and X across polls.
PadButtons db 0
PadEdges db 0
PadTick dd 0

PadModeText dd .off,.nav,.mouse
.off db 'JOYPAD1 DISABLED.',0
.nav db 'JOYPAD1 NAVIGATION MODE.',0
.mouse db 'JOYPAD1 MOUSE MODE.',0
PadKeysOnText db 'GUI KEYBOARD ENABLED.',0
PadKeysOffText db 'GUI KEYBOARD DISABLED.',0

%macro PadIfUp 2
    mov ebx,[%1]
    test ebx,ebx
    jz %2
    cmp ebx,448
    jae %2
    cmp byte[pressed+ebx],0
    je %2
%endmacro

GUIReadPad:
    mov byte[PadReserved],0
    mov al,[JoyPad1Move]
    cmp al,[PadEnabled]
    je .poll
    cmp byte[PadMode],PAD_MOUSE
    jne .enable
    call GUIReleasePointer
.enable:
    ; Start in the Misc Options default mode (nopts.c), with its keyboard setting.
    mov [PadEnabled],al
    test al,al
    jz .startmode
    mov al,[NOptPadMode]
    cmp al,PAD_MOUSE
    jbe .startmode
    mov al,PAD_NAV
.startmode:
    mov [PadMode],al
    call PadKeyboardDefault
    mov byte[PadButtons],0
.poll:
    cmp byte[PadEnabled],0
    je .return
    call JoyRead
    xor eax,eax
    PadIfUp pl1selk,.start
    or al,1
.start:
    PadIfUp pl1startk,.escape
    or al,2
.escape:
    PadIfUp pl1Xk,.edges
    or al,4
.edges:
    mov dl,[PadButtons]
    mov [PadButtons],al
    not dl
    and dl,al
    mov [PadEdges],dl
    ; Disabled still listens for Select. Start normally shares Enter.
    test al,1
    jnz .reserved
    cmp byte[PadMode],PAD_OFF
    je .return
    test al,2
    jz .return
.reserved:
    mov byte[PadReserved],1
    test dl,1
    jz .toggle
    call GUIReleasePointer
    movzx eax,byte[PadMode]
    inc eax
    cmp al,PAD_MOUSE
    jbe .changed
    xor eax,eax
.changed:
    mov [PadMode],al
    call PadKeyboardDefault
    mov eax,[PadModeText+eax*4]
    jmp .notice
.toggle:
    test dl,2
    jz .return
    xor byte[PadKeysOff],1
    mov eax,PadKeysOffText
    jnz .notice
    mov eax,PadKeysOnText
.notice:
    mov [GUICMessage],eax
    mov dword[GUICTimer],50
.return:
    ret

; GUI keyboard input for the mode in al: off in navigation or mouse mode when the Misc Options
; check box for that mode is ticked (by default only mouse mode), on when disabled.
PadKeyboardDefault:
    mov byte[PadKeysOff],0
    push edx
    cmp al,PAD_NAV
    jne .mouse
    mov dl,[NOptPadNavNoKeys]
    jmp .store
.mouse:
    cmp al,PAD_MOUSE
    jne .done
    mov dl,[NOptPadMouseNoKeys]
.store:
    and dl,1
    mov [PadKeysOff],dl
.done:
    pop edx
    ret

; Cancel pending clicks when changing pointer source.
GUIReleasePointer:
    mov byte[GUIpclicked],0
    mov byte[GUIHold],0
    mov byte[GUICHold],0
    mov byte[GUICBHold],0
    mov byte[GUIcwinpress],0
    mov byte[lastmouseholded],0
    mov word[mousebuttonstat],0
    mov dword[GUIkeydelay],0
    ret

%macro PadAxis 4
    mov eax,[%1]
    PadIfUp %2,%%positive
    sub eax,ecx
%%positive:
    PadIfUp %3,%%limit
    add eax,ecx
%%limit:
    cmp eax,%4
    jb %%store
    cmp byte[mousewrap],1
    je %%wrap
    test eax,eax
    mov eax,0
    js %%store
    mov eax,%4-1
    jmp %%store
%%wrap:
    test eax,eax
    js %%negative
    sub eax,%4
    jmp %%store
%%negative:
    add eax,%4
%%store:
    cmp eax,[%1]
    je %%done
    mov [%1],eax
    mov byte[MouseMoveOkay],1
%%done:
%endmacro

; Feed the standard click and drag handlers without needing a mouse driver.
GUIPadMouse:
    mov word[mousebuttonstat],0
    PadIfUp pl1Ak,.right
    or word[mousebuttonstat],1
.right:
    PadIfUp pl1Bk,.move
    or word[mousebuttonstat],2
.move:
    mov byte[MouseMoveOkay],0
    mov eax,[GUIt1cc]
    cmp eax,[PadTick]
    je ProcessMouseButtons
    mov [PadTick],eax
    mov ecx,1
    PadIfUp pl1Yk,.normal
    mov ecx,5
.normal:
    PadAxis GUImouseposx,pl1leftk,pl1rightk,256
    PadAxis GUImouseposy,pl1upk,pl1downk,224
    jmp ProcessMouseButtons

; These lists have no keyboard handler. Move the highlight and keep it visible.
%macro PadList 5
    cmp ebx,%1
    jne %%next
    mov ecx,[%2]
    cmp al,72
    jne %%down
    test ecx,ecx
    jz %%done
    dec ecx
    cmp ecx,[%3]
    jae %%store
    mov [%3],ecx
    jmp %%store
%%down:
    inc ecx
    cmp ecx,[%4]
    jae %%done
    mov edx,[%3]
    add edx,%5
    cmp ecx,edx
    jb %%store
    inc dword[%3]
%%store:
    mov [%2],ecx
%%done:
    ret
%%next:
%endmacro
