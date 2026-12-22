"""One-off edit of the shared assembly sources: the DOS build's choice of Internet, modem and IPX
netplay at run time (DOS_INTERNET) also for the Win32s build (ZSNES_W32S), as MULTI_REMOTE.
The Watt-32 parts stay DOS_INTERNET only."""
import re, sys
root = sys.argv[1]

def edit(path, pairs):
    p = root + '/' + path
    t = open(p, encoding='latin-1', newline='').read()
    for old, new, count in pairs:
        n = t.count(old)
        if n != count:
            raise SystemExit('%s: expected %d of %r, found %d' % (path, count, old, n))
        t = t.replace(old, new)
    open(p, 'w', encoding='latin-1', newline='').write(t)

nl = '\r\n' if '\r\n' in open(root + '/macros.mac', encoding='latin-1', newline='').read() else '\n'
def L(s):
    return s.replace('\n', nl)

edit('macros.mac', [(L('%ifndef __MSDOS__\n%define NET_INTERNET_CODE 1\n%elifdef DOS_INTERNET\n%define NET_INTERNET_CODE 1\n%endif\n'),
                     L('%ifndef __MSDOS__\n%define NET_INTERNET_CODE 1\n%elifdef DOS_INTERNET\n%define NET_INTERNET_CODE 1\n%endif\n'
                       '; Internet, modem and IPX netplay chosen at run time (WhichRemote): the DOS build with\n'
                       '; Internet support and the Win32s build.\n'
                       '%ifdef DOS_INTERNET\n%define MULTI_REMOTE 1\n%endif\n%ifdef ZSNES_W32S\n%define MULTI_REMOTE 1\n%endif\n'), 1)])

g = 'gui/gui.asm'
t = open(root + '/' + g, encoding='latin-1', newline='').read()
nl = '\r\n' if '\r\n' in t else '\n'
edit(g, [
    (L('%ifdef DOS_INTERNET\nEXTSYM ModemCheckCable\n'), L('%ifdef MULTI_REMOTE\nEXTSYM ModemCheckCable\n%endif\n%ifdef DOS_INTERNET\n'), 1),
    (L('%ifdef DOS_INTERNET\nMenuDat5 db 2, 3,1,2,0\n'), L('%ifdef MULTI_REMOTE\nMenuDat5 db 2, 3,1,2,0\n'), 1),
    (L("GUINetPlayMenuData\n%ifdef DOS_INTERNET\n"), L("GUINetPlayMenuData\n%ifdef MULTI_REMOTE\n"), 1),
    (L('%ifdef DOS_INTERNET\nNEWSYM DialNumber'), L('%ifdef MULTI_REMOTE\nNEWSYM DialNumber'), 1),
    (L('%ifdef DOS_INTERNET\nNEWSYM WhichRemote'), L('%ifdef MULTI_REMOTE\nNEWSYM WhichRemote'), 1),
    (L("%ifndef __MSDOS__\n    mov dword[GUINetPlayMenuData+1],'INTE'"), L("%ifndef __MSDOS__\n%ifndef ZSNES_W32S\n    mov dword[GUINetPlayMenuData+1],'INTE'"), 1),
    (L("    mov byte[MenuDat5+1],2\n%endif\n"), L("    mov byte[MenuDat5+1],2\n%endif\n%endif\n"), 1),
    (L('%ifdef DOS_INTERNET\n    ; In manual mode a live cable'), L('%ifdef MULTI_REMOTE\n    ; In manual mode a live cable'), 1),
    (L('%ifdef __MSDOS__\n    cmp byte[CNetType],10\n    jae .nomod\n    mov byte[CNetType],0\n.nomod\n%ifdef DOS_INTERNET\n    ; Rows are INTERNET, MODEM, IPX.'),
     L('%if %isdef(__MSDOS__) || %isdef(ZSNES_W32S)\n    cmp byte[CNetType],10\n    jae .nomod\n    mov byte[CNetType],0\n.nomod\n%ifdef MULTI_REMOTE\n    ; Rows are INTERNET, MODEM, IPX.'), 1),
    (L('%ifdef __MSDOS__\n%ifdef DOS_INTERNET\n    GUIDrawMenuM 140,16,10,3,GUINetPlayMenuData'), L('%if %isdef(__MSDOS__) || %isdef(ZSNES_W32S)\n%ifdef MULTI_REMOTE\n    GUIDrawMenuM 140,16,10,3,GUINetPlayMenuData'), 1),
])
edit('gui/guinetpl.inc', [
    (L('%ifdef DOS_INTERNET\n    ; Over a null-modem cable'), L('%ifdef MULTI_REMOTE\n    ; Over a null-modem cable'), 1),
    (L('%ifdef DOS_INTERNET\n    ; A null-modem cable (manual mode)'), L('%ifdef MULTI_REMOTE\n    ; A null-modem cable (manual mode)'), 1),
    (L('%ifdef DOS_INTERNET\n.gotcarrier\n%endif'), L('%ifdef MULTI_REMOTE\n.gotcarrier\n%endif'), 1),
    (L('%ifdef DOS_INTERNET\n    ; Null modem started from the command line'), L('%ifdef MULTI_REMOTE\n    ; Null modem started from the command line'), 1),
])
e = open(root + '/cpu/execute.asm', encoding='latin-1', newline='').read()
n = e.count(L('%ifdef DOS_INTERNET\n    cmp byte[WhichRemote],4\n    jne'))
edit('cpu/execute.asm', [
    (L('%ifdef DOS_INTERNET\nEXTSYM WhichRemote\n'), L('%ifdef MULTI_REMOTE\nEXTSYM WhichRemote\n'), 1),
    (L('%ifdef DOS_INTERNET\n    cmp byte[WhichRemote],4\n    jne'), L('%ifdef MULTI_REMOTE\n    cmp byte[WhichRemote],4\n    jne'), n),
])
print('edited; execute.asm selections:', n)

