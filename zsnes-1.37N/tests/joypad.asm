; Assemble twice so the GUI can use its normal external symbols.
%ifdef STUBS
global JoyRead,Check_Key,Get_Key,pressed,pl1selk,pl1startk,pl1Ak,pl1Bk,pl1Xk,pl1Yk,pl1upk,pl1downk,pl1leftk,pl1rightk,pl1Lk,pl1Rk,cfgsoundon,NumVideoModes
global romloadskip,queued,SoundDevice
SoundDevice: db 0
; Blank glyphs isolate the underline pixels in the actual dialog renderer.
global vidbuffer,ASCII2Font
ASCII2Font: times 256 db 0
vidbuffer: dd pixels
pixels: times 288*240 db 0
global UpdateSeasonalTitle,UDPConfig
global NetCryptoSelect,selection,PublicDirectory,PublicInLobby,PublicGameInfo
global PublicWaiting,PublicDirectoryButton,directoryAction,PublicLobbyInput
PublicLobbyInput:
    ret
UpdateSeasonalTitle:
    xor eax,eax
    ret
UDPConfig: db 0
PublicDirectory: db 0
PublicInLobby: db 0
PublicGameInfo: db 0
PublicWaiting: db 0
directoryAction: dd -1
PublicDirectoryButton:
    mov eax,[esp+4]
    mov [directoryAction],eax
    ret
selection: times 3 dd -1
NetCryptoSelect:
    mov eax,[esp+4]
    mov [selection],eax
    mov eax,[esp+8]
    mov [selection+4],eax
    mov eax,[esp+12]
    mov [selection+8],eax
    ret
romloadskip: db 0
queued: db 0
JoyRead:
    ret
Check_Key:
    mov al,[queued]
    ret
Get_Key:
    mov al,[queued]
    mov byte[queued],0
    ret
pressed: times 448 db 0
pl1selk: dd 54
pl1startk: dd 28
pl1Ak: dd 45
pl1Bk: dd 44
pl1Xk: dd 31
pl1Yk: dd 30
pl1upk: dd 72
pl1downk: dd 80
pl1leftk: dd 75
pl1rightk: dd 77
pl1Lk: dd 32
pl1Rk: dd 46
cfgsoundon: db 0
NumVideoModes: dd 19
; Misc Options (nopts.c) with its defaults.
global NOptPadMode,NOptPadNavNoKeys,NOptPadMouseNoKeys,NOptNoSoundDetect
global NOptShowInternet,NOptShowModem,NOptShowIPX
NOptShowInternet: db 1
NOptShowModem: db 1
NOptShowIPX: db 1
NOptPadMode: db 1
NOptPadNavNoKeys: db 0
NOptPadMouseNoKeys: db 1
NOptNoSoundDetect: db 0
%else
extern queued,selection,directoryAction
%include "gui/gui.asm"
section .text
global _start
%assign check 0
%macro assert 2
    %assign check check+1
    cmp %1,%2
    je %%ok
    mov ebx,check
    jmp finish
%%ok:
%endmacro
%macro typeKey 1
    mov byte[queued],%1
    call GUIgetcurrentinput
%endmacro
_start:
    mov byte[MouseDis],1
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],PAD_OFF
    mov byte[pressed+54],0
    mov byte[GUIpclicked],1
    mov byte[JoyPad1Move],1
    call GUIReadPad
    assert byte[PadMode],PAD_NAV
    assert byte[GUIpclicked],1
    ; Held Select changes mode only once.
    mov byte[pressed+54],1
    call GUIReadPad
    call GUIReadPad
    assert byte[PadMode],PAD_MOUSE
    assert dword[GUICMessage],PadModeText.mouse
    assert byte[PadKeysOff],1
    assert dword[GUICTimer],50
    mov byte[pressed+54],0
    mov byte[pressed+77],1
    mov byte[pressed+80],1
    mov byte[pressed+30],1
    inc dword[GUIt1cc]
    call GUIReadPad
    call ProcessMouse
    call ProcessMouse
    assert dword[GUImouseposx],5
    assert dword[GUImouseposy],5
    ; Suppress physical menu keys and queued letter shortcuts.
    mov byte[GUIcmenupos],2
    mov byte[queued],'Q'

    call GUIgetcurrentinput
    assert byte[GUIcmenupos],2
    assert byte[GUIcrowpos],0
    assert byte[queued],0
    mov byte[pressed+77],0
    mov byte[pressed+80],0
    mov byte[pressed+30],0
    ; Start is mapped to Enter. It must not activate the menu.
    mov byte[pressed+28],1
    call GUIReadPad
    call GUIgetcurrentinput
    call GUIReadPad
    assert byte[PadKeysOff],0
    assert byte[GUIcmenupos],2
    mov byte[pressed+28],0
    call GUIReadPad
    mov byte[pressed+28],1
    call GUIReadPad
    assert byte[PadKeysOff],1
    mov byte[pressed+28],0
    mov byte[GUIcmenupos],0
    mov byte[GUIwinptr],1
    ; Shoulder scroll in Video.
    mov byte[GUIwinorder],5
    mov byte[pressed+46],1
    call GUIReadPad
    call GUIgetcurrentinput
    assert dword[GUIcurrentvideocursloc],1
    mov byte[pressed+46],0
    ; Click the Sound checkbox and drag the title bar.
    mov byte[GUIwinorder],6
    mov byte[GUIwinactiv+6],1
    mov dword[GUIwinposx+24],20
    mov dword[GUIwinposy+24],20
    mov dword[GUImouseposx],33
    mov dword[GUImouseposy],46
    mov byte[pressed+45],1
    call GUIReadPad
    call ProcessMouse
    call ProcessMouse
    assert byte[cfgsoundon],1
    mov byte[pressed+45],0
    call ProcessMouse
    assert byte[GUIpclicked],0
    mov dword[GUImouseposy],25
    mov byte[pressed+45],1
    call ProcessMouse
    assert byte[GUIHold],1
    inc dword[GUIt1cc]
    mov byte[pressed+77],1
    call ProcessMouse
    assert dword[GUIwinposx+24],21
    mov byte[pressed+45],0
    mov byte[pressed+77],0
    call ProcessMouse
    assert byte[GUIHold],0
    mov byte[pressed+44],1
    call ProcessMouse
    assert word[mousebuttonstat],2
    mov byte[pressed+44],0
    call ProcessMouse
    ; Highlight SPEAKER (row 2) in the output list, then press SET.
    mov dword[GUImouseposx],21+140
    mov dword[GUImouseposy],20+26+2*8+3
    mov byte[pressed+45],1
    call ProcessMouse
    call ProcessMouse
    assert dword[GUISoundDevCurs],2
    assert byte[SoundDevice],0
    mov byte[pressed+45],0
    call ProcessMouse
    mov dword[GUImouseposx],21+150
    mov dword[GUImouseposy],20+66
    mov byte[pressed+45],1
    call ProcessMouse
    call ProcessMouse
    mov byte[pressed+45],0
    call ProcessMouse
    assert byte[SoundDevice],2
    ; The down arrow scrolls the four visible rows by one.
    mov dword[GUIScrolTim1],0
    mov dword[GUImouseposx],21+179
    mov dword[GUImouseposy],20+56
    mov byte[pressed+45],1
    call ProcessMouse
    call ProcessMouse
    assert dword[GUISoundDevView],1
    assert dword[GUISoundDevCurs],3
    mov byte[pressed+45],0
    call ProcessMouse
    assert byte[GUIHold],0
    mov byte[pressed+31],1
    call GUIReadPad
    call GUIgetcurrentinput
    assert byte[GUIwinptr],0
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],PAD_OFF
    assert byte[PadKeysOff],0
    mov byte[pressed+54],0
    call GUIReadPad
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],1
    ; Dialog shortcuts and Alt must respect the pad keyboard switch.
    mov byte[pressed+54],0
    mov byte[pressed+31],0
    mov byte[JoyPad1Move],0
    call GUIReadPad
    mov byte[GUIcmenupos],0
    mov byte[GUIwinptr],1
    mov byte[GUIwinorder],10
    typeKey 'i'
    assert byte[GUIEffect],5
    assert byte[FilteredGUI],0
    typeKey 'F'
    assert byte[FilteredGUI],1
    assert byte[GUIEffect],5
    typeKey 'p'
    assert byte[ClassicLobby],1
    typeKey 'p'
    mov byte[GUIwinorder],11
    ; Verify the five-pixel underline on the M of MISC OPTIONS and on both
    ; states of the Encryption button, including the one-pixel pressed offset.
    mov dword[GUIwinposx+11*4],25
    mov dword[GUIwinposy+11*4],20
    call DisplayGUIAbout
    mov esi,[vidbuffer]
    assert dword[esi+16+146+43*288],0E8E8E8E8h
    assert byte[esi+16+150+43*288],0E8h
    assert dword[esi+16+144+118*288],0E8E8E8E8h
    mov byte[GUICBHold],AboutCryptoButton
    call DisplayGUIAbout
    mov esi,[vidbuffer]
    assert dword[esi+16+145+119*288],0E8E8E8E8h
    mov byte[GUICBHold],0
    ; The options window (Misc Options, at 30,30): Santa, the F of April
    ; Fools, the N of the NAVIGATION radio button and the U of the MOUSE
    ; keyboard check box.
    mov dword[GUIwinposx+NOptsWindow*4],30
    mov dword[GUIwinposy+NOptsWindow*4],30
    call DisplayNOptsWindow
    mov esi,[vidbuffer]
    assert dword[esi+16+121+62*288],0E8E8E8E8h
    assert dword[esi+16+121+74*288],0E8E8E8E8h
    assert dword[esi+16+49+(30+NOptsPadY+18)*288],0E8E8E8E8h
    assert dword[esi+16+141+(30+NOptsPadY+44)*288],0E8E8E8E8h
    mov byte[GUIwinorder],NOptsWindow
    typeKey 's'
    assert byte[SantaMode],1
    typeKey 'f'
    assert byte[AprilMode],1
    typeKey 'r'
    assert byte[RomTransfer],1
    typeKey 'o'
    assert byte[NOptPadMode],2
    typeKey 'b'
    assert byte[NOptPadMode],0
    typeKey 'n'
    assert byte[NOptPadMode],1
    typeKey 'v'
    assert byte[NOptPadNavNoKeys],1
    typeKey 'v'
    assert byte[NOptPadNavNoKeys],0
    typeKey 'u'
    assert byte[NOptPadMouseNoKeys],0
    typeKey 'u'
    assert byte[NOptPadMouseNoKeys],1
    ; Clicks on the Joypad1 radio buttons and check boxes (window-relative).
    mov dword[GUImouseposx],30+NOptsPadMouseX+3
    mov dword[GUImouseposy],30+NOptsPadY+10+3
    mov byte[GUIwinactiv+NOptsWindow],1
    mov byte[pressed+45],1
    mov byte[JoyPad1Move],1
    mov byte[PadEnabled],1
    mov byte[PadMode],PAD_MOUSE
    call ProcessMouse
    call ProcessMouse
    mov byte[pressed+45],0
    call ProcessMouse
    assert byte[NOptPadMode],2
    mov dword[GUImouseposx],30+NOptsPadNavX+3
    mov dword[GUImouseposy],30+NOptsPadY+34+5
    mov byte[pressed+45],1
    call ProcessMouse
    call ProcessMouse
    mov byte[pressed+45],0
    call ProcessMouse
    assert byte[NOptPadNavNoKeys],1
    mov byte[PadMode],PAD_OFF
    mov byte[PadEnabled],0
    mov byte[JoyPad1Move],0
    mov byte[GUIwinactiv+NOptsWindow],0
    ; Use Joypad1 starts in the default mode with that mode's keyboard setting.
    mov byte[NOptPadMouseNoKeys],0
    mov byte[JoyPad1Move],1
    call GUIReadPad
    assert byte[PadMode],PAD_MOUSE
    assert byte[PadKeysOff],0
    ; Select still cycles: mouse, disabled, navigation (keyboard off: the
    ; NAVIGATION check box is ticked), mouse (keyboard on).
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],PAD_OFF
    assert byte[PadKeysOff],0
    mov byte[pressed+54],0
    call GUIReadPad
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],PAD_NAV
    assert byte[PadKeysOff],1
    mov byte[pressed+54],0
    call GUIReadPad
    ; Start still toggles the keyboard.
    mov byte[pressed+28],1
    call GUIReadPad
    assert byte[PadKeysOff],0
    mov byte[pressed+28],0
    call GUIReadPad
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],PAD_MOUSE
    assert byte[PadKeysOff],0
    mov byte[pressed+54],0
    mov byte[JoyPad1Move],0
    call GUIReadPad
    assert byte[PadMode],PAD_OFF
    ; Disabled as the default mode: Select still listens.
    mov byte[NOptPadMode],0
    mov byte[JoyPad1Move],1
    call GUIReadPad
    assert byte[PadMode],PAD_OFF
    assert byte[PadEnabled],1
    mov byte[pressed+54],1
    call GUIReadPad
    assert byte[PadMode],PAD_NAV
    mov byte[pressed+54],0
    mov byte[JoyPad1Move],0
    call GUIReadPad
    mov byte[NOptPadMode],1
    mov byte[NOptPadNavNoKeys],0
    mov byte[NOptPadMouseNoKeys],1
    mov byte[PadKeysOff],0
    ; Misc > About: M opens the options window, E the Encryption window.
    mov byte[GUIwinptr],1
    mov byte[GUIwinorder],11
    mov byte[GUIwinactiv+NOptsWindow],0
    typeKey 'm'
    assert byte[GUIwinorder+1],NOptsWindow
    assert byte[GUIwinptr],2
    mov byte[GUIwinactiv+NOptsWindow],0
    mov byte[GUIwinorder+1],0
    mov byte[GUIwinptr],1
    typeKey 'e'
    assert byte[GUIwinorder+1],CryptoWindow
    typeKey 'W'
    assert dword[selection+4],4
    assert dword[selection+8],1
    typeKey 'k'
    assert byte[GUIwinorder+2],AlgorithmsWindow
    typeKey '7'
    typeKey 'P'
    assert dword[selection],1
    assert dword[selection+4],6
    assert dword[selection+8],1

    ; Typing in the address field must never activate a shortcut.
    mov byte[GUIwinptr],1
    mov byte[GUIwinorder],8
    mov byte[CNetType],4
    typeKey 'u'
    assert byte[TCPIPAddress],'u'
    assert byte[UDPConfig],0
    mov byte[CNetType],20
    mov byte[PublicInLobby],1
    mov byte[PublicDirectory],1
    mov byte[PadKeysOff],1
    typeKey 'r'
    assert dword[directoryAction],-1
    mov byte[PadKeysOff],0
    typeKey 'r'
    assert dword[directoryAction],1
    xor ebx,ebx
finish:
    mov eax,1
    int 80h
%endif
