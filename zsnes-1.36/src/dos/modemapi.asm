; Modem / null-modem routines over the operating system's serial port API, with the names and
; register interface of modemrtn.asm (which programs the UART and its interrupt directly). The
; NetCom* functions do the work: the Win32 communications API in win32s/w32snet.c (Win32s build)
; or termios in linux/lnxnet.c (Linux).

%include "macros.mac"

EXTSYM NetComOpen,NetComClose,NetComPoll,NetComSend,NetComStatus

SECTION .data

%ifdef __LINUX__
NEWSYM UartType, db 4           ; 4: Linux serial port (shown in the modem window)
%else
NEWSYM UartType, db 3           ; 3: Windows communications driver
%endif
NEWSYM cantinitmodem, db 1
NEWSYM ModemInited, db 0
NEWSYM modembuffer, times 2048 db 0
NEWSYM modemhead, dd 0
NEWSYM modemtail, dd 0

SECTION .text

NEWSYM DosModemRTNAsmStart

; Out: dh = 1 and dl = the byte when one has arrived, else dh = 0.
NEWSYM ModemGetChar
    push eax
    push ecx
    push edx
    call NetComPoll
    pop edx
    pop ecx
    pop eax
    xor dh,dh
    push eax
    mov eax,[modemhead]
    cmp eax,[modemtail]
    je .none
    mov dh,1
    mov dl,[modembuffer+eax]
    inc dword[modemhead]
    and dword[modemhead],2047
.none
    pop eax
    ret

; Out: al = 1 when the modem status line (mask in ecx) is on. NetComStatus returns the Win32
; MS_*_ON bits: 10h CTS, 20h DSR, 40h ring, 80h carrier.
StatusLine:
    push ecx
    push edx
    call NetComStatus
    pop edx
    pop ecx
    test eax,ecx
    setnz al
    ret

NEWSYM ModemCheckRing
    push ecx
    mov ecx,40h                 ; MS_RING_ON
    call StatusLine
    pop ecx
    ret

NEWSYM ModemCheckDCD
    push ecx
    mov ecx,80h                 ; MS_RLSD_ON (carrier)
    call StatusLine
    pop ecx
    ret

; Null-modem cables often carry the remote DTR on DSR rather than DCD.
NEWSYM ModemCheckCable
    push ecx
    mov ecx,0A0h                ; MS_RLSD_ON or MS_DSR_ON
    call StatusLine
    pop ecx
    ret

; In: al = the byte. Out: al unchanged (callers send it again or store it), or 0 when it could
; not be sent, as the DOS routine does. Other registers are preserved.
NEWSYM ModemSendChar
    push eax
    push ecx
    push edx
    movzx eax,al
    push eax
    call NetComSend
    add esp,4
    test eax,eax
    pop edx
    pop ecx
    pop eax
    jnz .sent
    xor al,al
.sent
    ret

NEWSYM InitModem
    pushad
    mov byte[ModemInited],1
    call NetComOpen
    test eax,eax
    setnz byte[cantinitmodem]
    popad
    ret

NEWSYM ModemClearBuffer
    mov dword[modemhead],0
    mov dword[modemtail],0
    ret

NEWSYM DeInitModem
    cmp byte[ModemInited],1
    je .open
    ret
.open
    pushad
    mov byte[ModemInited],0
    push dword 0
    call NetComClose
    add esp,4
    popad
    ret

; Hang up (as the DOS code: drop DTR, send a carriage return, raise DTR again) and keep the port.
NEWSYM DeInitModemC
    cmp byte[ModemInited],1
    je .open
    ret
.open
    pushad
    push dword 1
    call NetComClose
    add esp,4
    call NetComOpen
    popad
    ret

NEWSYM DosModemRTNAsmEnd
