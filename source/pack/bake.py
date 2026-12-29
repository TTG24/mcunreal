# bake.py: the editor build makes every material once and saves it to dev/mcunreal/Content/MCBaked (MCMat.h). Needed before a build without the editor is packaged, whenever a material or its HLSL has changed.
import os, sys, time, glob
os.environ['MC_TITLE'] = '1'; sys.path.insert(0, 'G:/minecraftunreal/dev/tests'); import mcdev
D = 'G:/minecraftunreal/dev/mcunreal/Content/MCBaked'
for f in glob.glob(D + '/*.uasset'): os.remove(f) # made by this script only
c = mcdev.Client('BAKE', ['-mcbake']); 
try:
    m = c.wait(r'BAKED: (\d+) materials saved, (\d+) wrong', 170); print(m.group(0)); L = c.text().splitlines()
    for l in L:
        if 'LogMCMat' in l or 'PREPARE:' in l or 'SavePackage' in l and 'rror' in l or 'Failed to compile Material' in l: print(l[24:260])
    time.sleep(2); F = sorted(os.path.basename(f)[:-7] for f in glob.glob(D + '/*.uasset')); print(len(F), 'files:', ' '.join(F)); sys.exit(int(m.group(2)) > 0)
finally: c.leave()
