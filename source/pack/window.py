# window.py: the program with a real window, as play.bat starts it, on a Windows desktop of its own that nobody sees (no focus, no mouse, nothing on the user's screen). Title screen, a world of the test copy, quit
import ctypes as C, ctypes.wintypes as W, os, sys, time, shutil, re
S='G:/minecraftunreal/dev/mcunreal/Saved/'; EXE='G:/minecraftunreal/dev/pack/out/Windows/MCUnreal/Binaries/Win64/MCUnreal.exe'; K=C.WinDLL('kernel32',use_last_error=True); U=C.WinDLL('user32',use_last_error=True)
U.CreateDesktopW.restype=W.HANDLE; D=U.CreateDesktopW('mctest',None,None,0,0x10000000,None); assert D, C.get_last_error()
class SI(C.Structure): _fields_=[('cb',W.DWORD),('r',W.LPWSTR),('desk',W.LPWSTR),('title',W.LPWSTR)]+[(f'd{i}',W.DWORD) for i in range(8)]+[('show',W.WORD),('cb2',W.WORD),('r2',C.c_void_p),('i',W.HANDLE),('o',W.HANDLE),('e',W.HANDLE)]
class PI(C.Structure): _fields_=[('p',W.HANDLE),('t',W.HANDLE),('pid',W.DWORD),('tid',W.DWORD)]
if os.path.exists(S+'options.txt'): shutil.copyfile(S+'options.txt',S+'options.keep')
o=open('G:/minecraftunreal/mcunreal/Saved/options.txt',encoding='utf-8').read(); o=re.sub(r'(?m)^soundCategory_master:.*$','soundCategory_master:0.0',o); open(S+'options.txt','w',encoding='utf-8').write(o); os.makedirs(S+'Config/Windows',exist_ok=True); shutil.copyfile('G:/minecraftunreal/mcunreal/Saved/Config/Windows/GameUserSettings.ini',S+'Config/Windows/GameUserSettings.ini')
open(S+'mc_cmd_WIND.txt','w').write('# idle\n'); L=S+'Logs/WIND.log'; os.path.exists(L) and os.remove(L)
cmd=f'"{EXE}" -UserDir=G:/minecraftunreal/dev/mcunreal/ {" ".join(sys.argv[1:])} -windowed -ResX=1920 -ResY=1080 -mc.username=WIND -mc.worldport=25610 "-ExecCmds=mc.test.cmdfile.path mc_cmd_WIND.txt,t.MaxFPS 30" -abslog={L}'
si=SI(); si.cb=C.sizeof(SI); si.desk='WinSta0\\mctest'; pi=PI(); buf=C.create_unicode_buffer(cmd); assert K.CreateProcessW(None,buf,None,None,False,0,None,None,C.byref(si),C.byref(pi)), C.get_last_error()
K.WaitForSingleObject.argtypes=[W.HANDLE,W.DWORD]; t0=time.time(); alive=lambda: K.WaitForSingleObject(pi.p,0)==258; text=lambda: open(L,encoding='utf-8',errors='replace').read() if os.path.exists(L) else ''
def do(x): open(S+'mc_cmd_WIND.txt','w').write(x+'\n'); time.sleep(1)
while alive() and time.time()-t0<90 and 'realistic look ready' not in text(): time.sleep(1)
time.sleep(4); print('alive at the title', alive(), round(time.time()-t0),'s'); do('mc.test.shot wind_title.png'); time.sleep(3); do('Quit'); K.WaitForSingleObject(pi.p,40000); c=W.DWORD(); K.GetExitCodeProcess(pi.p,C.byref(c)); print('exit code',c.value); 
if alive(): K.TerminateProcess(pi.p,1); print('had to be ended')
T=text(); print('\n'.join(l[30:210] for l in T.splitlines() if re.search(r'rror|Fatal|nsure|FrameGen|DLSS-G|Streamline.*(support|fail)|swap ?chain|PREPARE|GRAPHICS|Resolution',l) and 'CVar' not in l and 'aqProf' not in l)[:3500])
if os.path.exists(S+'options.keep'): shutil.move(S+'options.keep',S+'options.txt')
