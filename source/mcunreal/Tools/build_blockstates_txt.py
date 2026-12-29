# all block state jsons of the client jar in one file for World/MCModels.cpp: a pack may replace only the models they point at
import zipfile,json
Z=zipfile.ZipFile('G:/minecraftunreal/mc264-data/client-26.4.jar'); P='assets/minecraft/blockstates/'; n=0
with open('G:/minecraftunreal/mcunreal/Content/MCUnreal/Data/mcblockstates.txt','w',encoding='utf-8',newline='\n') as f:
    for e in sorted(Z.namelist()):
        if e.startswith(P) and e.endswith('.json'): f.write('minecraft:'+e[len(P):-5]+'\t'+json.dumps(json.loads(Z.read(e)),separators=(',',':'))+'\n'); n+=1
print(n,'block states')
