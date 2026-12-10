import sys, math
path = sys.argv[1]
rows = []
for ln in open(path):
    tok = ln.replace('(',' ').replace(')',' ').replace(',',' ').replace('=',' ').split()
    # t hp N p x y R r cl c v x y kb k mv x y sk s gcd g cast c ...
    try:
        d = {}
        i=0
        # simple key-value parse
        parts = ln.split()
        t=int(parts[0])
        kv={}
        for p in parts[1:]:
            if '=' in p:
                k,v=p.split('=')
                kv[k]=v
        px,py = kv['p'].strip('()').split(',')
        vx,vy = kv['v'].strip('()').split(',')
        mx,my = kv['mv'].strip('()').split(',')
        rows.append(dict(t=t,hp=int(kv['hp']),x=float(px),y=float(py),R=float(kv['R']),
                         cl=float(kv['cl']),vx=float(vx),vy=float(vy),kb=float(kv['kb']),
                         mx=float(mx),my=float(my),sk=int(kv['sk']),cast=int(kv['cast']),
                         gcd=int(kv['gcd']),tele=int(kv['tele'])))
    except Exception as e:
        pass

for r in rows:
    d=math.hypot(r['x'],r['y']); sp=math.hypot(r['vx'],r['vy']); m=math.hypot(r['mx'],r['my'])
    if r['t']%5==0 or r['cl']<0:
        print(f"t={r['t']:3d} hp={r['hp']:3d} d={d:5.1f} R={r['R']:5.1f} cl={r['cl']:6.1f} "
              f"spd={sp:5.1f} kb={r['kb']:5.1f} mv={m:.2f} sk={r['sk']:2d} cast={r['cast']:2d} tele={r['tele']}")
