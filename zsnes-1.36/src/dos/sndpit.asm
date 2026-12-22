;Copyright (C) 1997-2001 ZSNES Team ( zsknight@zsnes.com / _demo_@zsnes.com )
;
;This program is free software; you can redistribute it and/or
;modify it under the terms of the GNU General Public License
;as published by the Free Software Foundation; either
;version 2 of the License, or (at your option) any later
;version.
;
;This program is distributed in the hope that it will be useful,
;but WITHOUT ANY WARRANTY; without even the implied warranty of
;MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
;GNU General Public License for more details.
;
;You should have received a copy of the GNU General Public License
;along with this program; if not, write to the Free Software
;Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.

; Timer interrupt for the PC speaker and LPT DAC (dos/sndcard.c). PIT
; counter 0 runs at the sample rate. Each tick plays one queued sample,
; advances the 60/50 Hz game timer by the divisor, and chains to the BIOS
; handler at 18.2 Hz like handler8h.

%include "macros.mac"

EXTSYM dssel,Game60hzcall,timercount,oldhand8o

SND_PIT_RING equ 8192

SECTION .data
NEWSYM SndPitMode,    db 0      ; 1 = PC speaker (counter 2), 2 = LPT DAC
NEWSYM SndPitLast,    db 80h    ; repeated when the ring runs empty
NEWSYM SndPitPort,    dw 378h
NEWSYM SndPitDivisor, dd 65536
NEWSYM SndPitRead,    dd 0
NEWSYM SndPitWrite,   dd 0
NEWSYM SndPitFrame,   dd 0
NEWSYM SndPitBios,    dd 0

SECTION .bss
NEWSYM SndPitRing, resb SND_PIT_RING

SECTION .text
NEWSYM SndPitHandler
    cli
    push ds
    push eax
    push edx
    mov ax,[cs:dssel]
    mov ds,ax

    mov edx,[SndPitRead]
    cmp edx,[SndPitWrite]
    je .hold
    mov al,[SndPitRing+edx]
    inc edx
    and edx,SND_PIT_RING-1
    mov [SndPitRead],edx
    mov [SndPitLast],al
    jmp .play
.hold:
    mov al,[SndPitLast]
.play:
    cmp byte[SndPitMode],1
    jne .lpt
    out 42h,al                  ; counter 2, mode 0: starts one pulse
    jmp .timers
.lpt:
    mov dx,[SndPitPort]
    out dx,al

.timers:
    mov eax,[SndPitDivisor]
    add eax,[SndPitFrame]
    cmp eax,[timercount]
    jb .noframe
    sub eax,[timercount]
    call Game60hzcall
.noframe:
    mov [SndPitFrame],eax

    mov eax,[SndPitDivisor]
    add [SndPitBios],eax
    cmp dword[SndPitBios],65536
    jb .nobios
    sub dword[SndPitBios],65536
    pushf
    call far [oldhand8o]
.nobios:
    mov al,20h
    out 20h,al
    pop edx
    pop eax
    pop ds
    sti
    iretd
