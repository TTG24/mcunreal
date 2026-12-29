# llm.py: the last memory list of a run with -llm -llmcsv, largest first
import glob,os,csv,sys
f=max((f for f in glob.glob('G:/minecraftunreal/dev/mcunreal/Saved/Profiling/LLM/LLM_*.csv')),key=os.path.getmtime)
R=list(csv.reader(open(f,encoding='utf-8',errors='replace'))); H=R[0]; L=[r for r in R[1:] if len(r)>=len(H)-2][-1]
P=sorted(((float(v),h) for h,v in zip(H,L) if v.strip()),reverse=True); print('; '.join(f'{h} {v:.0f}' for v,h in P if v>=(float(sys.argv[1]) if len(sys.argv)>1 else 4)))
