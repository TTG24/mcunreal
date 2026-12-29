# first.py NAME: a start as on a computer that has never run this version: the program under a name the graphics driver has not seen (test u10)
import os, sys, shutil
D='G:/minecraftunreal/dev/pack/fresh/MCUnreal/Binaries/Win64/'; N=D+sys.argv[1]+'.exe'; shutil.copyfile(D+'MCUnreal.exe', N); os.environ['MC_EXE']=N
os.environ.update(OPTS='graphicsPreset:custom;fabulousLook:2;ultraLook:3;ultraPath:1;upscaler:2;ultraReconstruct:true;ultraTracks:true;ultraFine:true;ultraLens:true;ultraFog:true;ultraGlare:true', LIMIT='300', FAB_PROJ='G:/minecraftunreal/dev/mcunreal')
try: sys.argv=['ug.py','u10','x']; os.chdir('G:/minecraftunreal/dev/wip/ultragame'); exec(open('tests/ug.py',encoding='utf-8').read())
finally:
    try: os.remove(N)
    except OSError: pass
