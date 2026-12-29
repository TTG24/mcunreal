# smoke.py: does the build without the editor start? log lines with errors, then it quits
import os, sys, time
os.environ['MC_TITLE'] = '1'; os.environ.setdefault('MC_EXE', 'G:/minecraftunreal/dev/pack/out/Windows/MCUnreal/Binaries/Win64/MCUnreal.exe'); sys.path.insert(0, 'G:/minecraftunreal/dev/tests'); import mcdev
c = mcdev.Client('PACK'); end = time.time() + float(sys.argv[1] if len(sys.argv) > 1 else 40)
try:
    while time.time() < end and c.p.poll() is None and 'ray traced look ready' not in c.text(): time.sleep(1)
    print('ended with', c.p.poll()); c.do('mc.test.shot pack_title.png') if c.p.poll() is None and len(sys.argv) > 2 else None
    L = [l[30:290] for l in c.text().splitlines()]; print(len(L), 'lines'); bad = [l for l in L if 'rror' in l or 'atal' in l or 'nsure' in l or 'MCMat' in l or 'PREPARE' in l or 'missing' in l]; print('\n'.join(bad[:40])); print('---'); print('\n'.join(L[-6:]))
finally: c.leave(); print("exit code", c.p.poll())
