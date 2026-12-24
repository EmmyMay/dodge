import csv,sys,collections
d=sys.argv[1]
rows=list(csv.reader(open(d+'/autopilot.csv')))[1:]
p=[r for r in rows if r[3]=='pass']
g=[float(r[5]) for r in p]
print('passes',len(p),'hit<-12',sum(x<-12 for x in g),'touch',sum(-12<=x<0 for x in g),'close0-10',sum(0<=x<10 for x in g),'perfect10-45',sum(10<=x<45 for x in g),'returned',sum(r[7]=='1' for r in p))
ic=[float(r[4]) for r in rows if r[3]=='icicle']
print('icicles',len(ic),'hit',sum(x<0 for x in ic),'close<10',sum(0<=x<10 for x in ic))
m=collections.Counter(r[4] for r in rows if r[3]=='move'); print('moves',sum(m.values()),dict(m))
w=collections.Counter(r[5] for r in rows if r[3]=='move'); print('why',dict(w))
f=list(csv.DictReader(open(d+'/frames.csv')))
print('last frame phase',f[-1]['phase'],'wave',f[-1]['wave'],'surv',f[-1]['survival'],'score',f[-1]['score'],'lives',f[-1]['lives'])
bt=0;prev=0
for r in f:
  c=float(r['dodgecam'])>0
  if c and not prev: bt+=1
  prev=c
print('bullettimes',bt)
for r in p:
  if float(r[5])<0: print('  hit frame',r[0],'type',r[4],'gap',r[5])
