# exitcrash.py: runs the package below the debugger, title screen, quit; what breaks at the end is written down
import os, sys, time, subprocess as sp
EXE='G:/minecraftunreal/dev/pack/out/Windows/MCUnreal/Binaries/Win64/'+(sys.argv[1] if len(sys.argv)>1 else 'MCUnreal.exe'); S='G:/minecraftunreal/dev/mcunreal/Saved/'; open(S+'mc_cmd_PACK.txt','w').write('# idle\n'); O='G:/minecraftunreal/dev/results/cdb_exit.txt'
p=sp.Popen(['C:/Program Files (x86)/Windows Kits/10/Debuggers/x64/cdb.exe','-g','-G','-logo',O,'-y',os.path.dirname(EXE),'-c','sxd ibp; sxd eh; sxe av; g; .echo BROKE; kn 30; q',EXE,'-UserDir=G:/minecraftunreal/dev/mcunreal/','-unattended','-RenderOffscreen','-ResX=1280','-ResY=720','-mcnoinput','-mc.username=PACK','-ExecCmds=mc.test.cmdfile.path mc_cmd_PACK.txt',f'-abslog={S}Logs/PACK.log'],stdout=sp.DEVNULL,stderr=sp.DEVNULL,env={**os.environ,'ALSOFT_DRIVERS':'null'})
time.sleep(30); open(S+'mc_cmd_PACK.txt','w').write('Quit\n')
try: p.wait(60); print('ended', p.returncode)
except Exception: sp.run(['taskkill','/T','/F','/PID',str(p.pid)]); print('had to be ended')
t=open(O,errors='replace').read(); i=t.find('BROKE'); print(t[max(0,i-900):i+3500] if i>=0 else t[-1200:])
