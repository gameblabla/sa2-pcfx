#!/usr/bin/env python3
"""FXM2 -> FXM3, the same registers in every field: fxm3.py OUTDIR      (all songs of build/soundbox/psg; pack.py uses enc(). The format: FORMAT.md)
FXM2 has one stream for all channels, two bytes a volume step and one more a field; here each channel has its own stream and most steps are one byte."""
import sys,glob,os,struct
from collections import Counter
def parse(b):
    assert b[:4]==b'FXM2'; nw=b[4]; so,lo,n=struct.unpack_from('<3I',b,8); p=so; end=so+n; ev=[]; f=0
    fields=[]; cur=[]
    lf=None
    while p<end:
        if p==lo and b[5]&1: lf=len(fields)
        o=b[p]; p+=1
        if o>=0x80:
            if o==0xff: break
            fields.append(cur); cur=[]
            for _ in range(o-0x80): fields.append([])
        elif o>=0x50: assert o==0x50
        elif o<0x40:
            v=o&7; per=ctl=bal=None
            if o&8: per=b[p]|b[p+1]<<8; p+=2
            if o&16: ctl=b[p]; p+=1
            if o&32: bal=b[p]; p+=1
            cur.append(('r',v,per,ctl,bal))
        elif o<0x48: cur.append(('w',o&7,b[p])); p+=1
        else: cur.append(('n',o&7,b[p])); p+=1
    if cur: fields.append(cur)
    return nw,so,n,lf,fields
def regs(F):                     # per channel: list of (field, dict of changed registers)
    ch=[[] for _ in range(6)]
    for f,ops in enumerate(F):
        d=[{} for _ in range(6)]
        for o in ops:
            v=o[1]
            if o[0]=='w': d[v]['w']=o[2]
            elif o[0]=='n': d[v]['n']=o[2]
            else:
                if o[2] is not None: d[v]['p']=o[2]
                if o[3] is not None: d[v]['c']=o[3]
                if o[4] is not None: d[v]['b']=o[4]
        for v in range(6):
            if d[v]: ch[v].append((f,d[v]))
    return ch
K={'p':8,'c':16,'b':32,'w':64,'n':128}
def enc(b):
    nw,so,n,lf,F=parse(b); assert so==20+32*nw and b[so+n-1]==0xFF; ch=regs(F); nf=len(F); parts=[]          # per channel: (intro tokens, loop tokens)
    for v in range(6):
        tk=[[],[]]; last=0; vol=None; part=0
        for f,d in ch[v]:
            if lf is not None and not part and f>=lf: tk[0].append(('wait',lf-last)); last=lf; vol=None; part=1
            g=f-last; last=f
            if set(d)=={'c'} and vol and d['c'] and not (d['c']^vol)&0xE0 and g<256: tk[part].append(('v',g,(d['c']&31)-(vol&31),d['c']))
            else: tk[part].append(('e',g,d))
            if 'c' in d: vol=d['c']
        if lf is not None and not part: tk[0].append(('wait',lf-last)); last=lf; part=1
        tk[part].append(('end',nf-last)); parts.append(tk)
    A=[t for tk in parts for q in tk for t in q]
    vt=[k for k,_ in Counter((t[1],t[2]) for t in A if t[0]=='v').most_common(112)]
    def key(t): return tuple(sorted((t[2] if t[0]=='e' else {'c':t[3]}).items()))
    w=lambda k:sum(2 if a=='p' else 1 for a,_ in k)
    ec=Counter(key(t) for t in A if t[0]=='e' or (t[0]=='v' and (t[1],t[2]) not in vt))
    sets=sorted((k for k,c in ec.items() if c*(1+w(k))>6 and not {'w','n'}<=set(dict(k))),key=lambda k:-ec[k]*(1+w(k)))[:255]
    ix={k:i for i,k in enumerate(sets)}; vi={k:i for i,k in enumerate(vt)}
    def code(q):                 # a list of tokens: whatever a gap leads to, whole
        tokens=[]
        for t in q:
            o=bytearray(); tokens.append(o)
            if t[0] in('wait','end'): o+=struct.pack('<BH',0xF0+(t[0]=='end'),t[1]); continue
            if t[0]=='v' and (t[1],t[2]) in vi: o.append(vi[t[1],t[2]]); continue
            g=t[1]
            if g>127: o+=struct.pack('<BH',0xF0,g-127); g=127
            k=key(t); o.append(0x70+g)
            if k in ix: o.append(ix[k]); continue
            d=dict(k); o+=bytes((0xFF,sum(K[a] for a in d)))
            for a in 'wnpcb':
                if a in d: o+=struct.pack('<H',d[a]) if a=='p' else bytes((d[a],))
        return tokens
    said=bytearray(); at=[]; seen={}      # all streams so far; the place of each token; where pairs of tokens stand
    def body_of(tokens,base):    # what was said before is played from there: F2, u16 place, u16 bytes
        tokens=[bytes(t) for t in tokens]; i=0
        while i<len(tokens):
            best=(0,0,0)
            for j in seen.get(tuple(tokens[i:i+2]),()):
                n=size=0
                while i+n<len(tokens) and j+n<len(at) and at[j+n][0]==tokens[i+n]: size+=len(tokens[i+n]); n+=1
                best=max(best,(size,n,j))
            size,n,j=best
            if size>6:
                said.extend(struct.pack('<BHH',0xF2,base+at[j][1],size)); at.append((None,0)); i+=n; continue
            plain=tokens[i][0]!=0xF1 and not (tokens[i][0]==0xF0 and len(tokens[i])==3)
            at.append((tokens[i] if plain else None,len(said))); said.extend(tokens[i]); i+=1
            if len(at)>1 and at[-1][0] and at[-2][0]: seen.setdefault((at[-2][0],at[-1][0]),[]).append(len(at)-2)
    head=36+224+6*len(sets); st=[];lo=[]; base=head+32*nw
    for tk in parts: st.append(base+len(said)); body_of(code(tk[0]),base); at.append((None,0)); lo.append(base+len(said)); body_of(code(tk[1]),base); at.append((None,0))
    body=bytes(said)
    vb=b''.join(struct.pack('<Bb',*k) for k in vt).ljust(224,b'\0'); sb=b''
    for k in sets: d=dict(k); sb+=bytes((sum(K[a] for a in d),d.get('p',0)&255,d.get('p',0)>>8,d.get('c',0),d.get('b',0),d.get('w',d.get('n',0))))
    out=b'FXM3'+bytes((nw,lf is not None,len(sets),0))+struct.pack('<12H2H',*st,*lo,lf or 0,nf)+vb+sb+b[20:so]+body
    assert len(out)<65536; return out
if __name__=='__main__':
    O=sys.argv[1]; os.makedirs(O,exist_ok=True); r=[]
    for f in sorted(glob.glob('build/soundbox/psg/*.fxm')):
        b=open(f,'rb').read(); d=enc(b); open(f'{O}/{os.path.basename(f)[:2]}.fx3','wb').write(d); r.append((len(b),len(d),os.path.basename(f)))
    r.sort(reverse=True); sec=lambda n:-(-n//2048)
    print("total",sum(x[0] for x in r),"->",sum(x[1] for x in r),"| five largest",r[:5]); m=max(x[1] for x in r); m2=sorted(x[1] for x in r)[::-1][:5]
    print("largest five new",m2,"sectors",[sec(x) for x in m2])
