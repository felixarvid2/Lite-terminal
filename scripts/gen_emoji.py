import math
W=H=16
def grid(): return [['.']*W for _ in range(H)]
def put(g,x,y,c):
    x=int(x); y=int(y)
    if 0<=x<W and 0<=y<H: g[y][x]=c
def output(name, cp, g):
    rows=[ ''.join(r) for r in g ]
    out=[f"static const char *const art_{name}[16] = {{"]
    for r in rows: out.append(f'    "{r}",')
    out.append("};")
    return "\n".join(out), (name, cp)

arts=[]
# 1F600 grinning face
g=grid()
for y in range(H):
    for x in range(W):
        d=math.hypot(x-7.5,y-7.5)
        if d<=7.0: g[y][x]='Y'
        if d>6.3: g[y][x]='O'
for (ex,ey) in [(4,5),(10,5)]:
    for dx in range(2):
        for dy in range(2): put(g,ex+dx,ey+dy,'K')
for (x,y) in [(4,9),(5,10),(6,11),(7,11),(8,11),(9,11),(10,10),(11,9)]: put(g,x,y,'K')
arts.append(output("grin",0x1F600,g))
# 2764 heart
g=grid()
for y in range(H):
    for x in range(W):
        c1=math.hypot(x-5,y-5)<=3.4
        c2=math.hypot(x-10,y-5)<=3.4
        tri = y>=6 and abs(x-7.5) <= (14.2-y)*0.78
        if c1 or c2 or tri: g[y][x]='R'
for (x,y) in [(4,4),(5,4),(4,5),(10,4)]: put(g,x,y,'P')
for (x,y) in [(6,13),(7,13),(8,13),(9,13)]: put(g,x,y,'r')
arts.append(output("heart",0x2764,g))
# 1F525 fire
g=grid()
ow=[1,1,1,2,2,3,3,4,4,5,5,5,6,5,4,2]
iw=[0,0,0,0,0,1,1,1,2,2,3,3,4,3,3,1]
ww=[0,0,0,0,0,0,0,0,0,0,0,1,2,3,2,0]
for y in range(H):
    for x in range(W):
        d=abs(x-7.5)
        if d<=ow[y]: g[y][x]='O'
        if d<=iw[y]: g[y][x]='Y'
        if d<=ww[y]: g[y][x]='W'
arts.append(output("fire",0x1F525,g))
# 2705 check
g=grid()
def seg(x0,y0,x1,y1):
    for t in range(0,101,2):
        px=x0+(x1-x0)*t/100; py=y0+(y1-y0)*t/100
        for dx in (-1,0,1):
            for dy in (-1,0,1):
                if abs(dx)+abs(dy)<=1: put(g,round(px)+dx,round(py)+dy,'G')
seg(2,8,6,12); seg(6,12,13,3)
for y in range(H):
    for x in range(W):
        if g[y][x]=='G':
            for nx,ny in ((1,0),(-1,0),(0,1),(0,-1)):
                if 0<=x+nx<W and 0<=y+ny<H and g[y+ny][x+nx]=='.': g[y+ny][x+nx]='g'; break
arts.append(output("check",0x2705,g))
# 274C cross
g=grid()
for y in range(H):
    for x in range(W):
        d1=abs((y-3)-(x-3))/math.sqrt(2)
        d2=abs((y-3)-((12)-(x-3)))/math.sqrt(2)
        if (3<=x<=12 and 3<=y<=12) and (d1<=1.1 or d2<=1.1): g[y][x]='R'
arts.append(output("cross",0x274C,g))
# 26A0 warning
g=grid()
for y in range(H):
    for x in range(W):
        if y>=2 and abs(x-7.5) <= (y-1.6)*0.62: g[y][x]='Y'
for y in range(H):
    for x in range(W):
        if g[y][x]=='Y':
            edge=False
            for nx,ny in ((1,0),(-1,0),(0,1),(0,-1)):
                if not (0<=x+nx<W and 0<=y+ny<H) or g[y+ny][x+nx]=='.': edge=True
            if edge: g[y][x]='K'
for y in range(5,10): put(g,7,y,'K'); put(g,8,y,'K')
for y in (11,12): put(g,7,y,'K'); put(g,8,y,'K')
arts.append(output("warn",0x26A0,g))
# 1F680 rocket
g=grid()
for y in range(3,12):
    for x in range(6,10): g[y][x]='W'
for y in range(4,11):
    for x in range(6,10):
        if x in (6,9): g[y][x]='D'
put(g,7,1,'R'); put(g,8,1,'R'); put(g,7,2,'R'); put(g,8,2,'R')
for y in range(8,12):
    for x in (4,5,10,11): g[y][x]='R'
for (x,y) in [(7,5),(8,5),(7,6),(8,6)]: put(g,x,y,'B')
for y in range(12,16):
    put(g,7,y,'O'); put(g,8,y,'O')
put(g,7,10,'K'); put(g,8,10,'K')
arts.append(output("rocket",0x1F680,g))
# 1F389 confetti
g=grid()
cols=['R','Y','G','B','P','O','W']
pts=[(2,2),(5,1),(9,2),(12,3),(3,5),(7,5),(11,6),(1,8),(5,9),(9,8),(13,9),(3,11),(7,12),(11,12),(14,4),(15,7),(6,14),(10,14),(2,13)]
for i,(x,y) in enumerate(pts):
    c=cols[i%len(cols)]
    put(g,x,y,c); put(g,x+1,y,c); put(g,x,y+1,c)
    if i%3==0: put(g,x+1,y+1,c)
arts.append(output("party",0x1F389,g))
# 2B50 star
g=grid()
for y in range(H):
    for x in range(W):
        dx=x-7.5; dy=y-7.5
        r=math.hypot(dx,dy)
        th=math.atan2(dy,dx)+math.pi/2
        rr=3.0+3.8*(0.5+0.5*math.cos(5*th))
        if r<=rr: g[y][x]='Y'
for y in range(H):
    for x in range(W):
        if g[y][x]=='Y':
            for nx,ny in ((1,0),(-1,0),(0,1),(0,-1)):
                if not (0<=x+nx<W and 0<=y+ny<H) or g[y+ny][x+nx]=='.': g[y][x]='O'; break
arts.append(output("star",0x2B50,g))
# 1F319 moon
g=grid()
for y in range(H):
    for x in range(W):
        if math.hypot(x-7.5,y-7.5)<=7.0 and math.hypot(x-11,y-5)>=5.6: g[y][x]='Y'
for y in range(H):
    for x in range(W):
        if g[y][x]=='Y':
            for nx,ny in ((1,0),(-1,0),(0,1),(0,-1)):
                if not (0<=x+nx<W and 0<=y+ny<H) or g[y+ny][x+nx]=='.':
                    g[y][x]='O'; break
arts.append(output("moon",0x1F319,g))

c=[]
c.append('/* LightTerm – inbyggda bilder för emoji som saknar tecken i teckensnitten.\n * SPDX-License-Identifier: MIT\n *\n * Rutnäten är 16x16 tecken och genereras av scripts/gen_emoji.py.\n */')
c.append('#include "lightterm.h"\n#include <stddef.h>\n')
for src,name in arts: c.append(src)
c.append('static const struct { uint32_t cp; const char *const *rows; const char *name; } emoji_table[] = {')
for src,name in arts:
    nm=src.split("art_")[1].split("[")[0]
    cp=None
    for s,n in arts:
        if n[0]==nm: cp=n[1]
    c.append(f'    {{ 0x{cp:X}u, art_{nm}, "{nm}" }},')
c.append('};\n')
c.append('''uint32_t
lt_emoji_pixel(char c)
{
    switch (c) {
    case 'K': return 0x1a1a1a;
    case 'W': return 0xffffff;
    case 'Y': return 0xffcc33;
    case 'y': return 0xffe680;
    case 'O': return 0xff8c1a;
    case 'R': return 0xe63946;
    case 'r': return 0xb3202c;
    case 'G': return 0x2ecc71;
    case 'g': return 0x1e9e55;
    case 'B': return 0x3b82f6;
    case 'b': return 0x93c5fd;
    case 'P': return 0xff8fb1;
    case 'N': return 0x8b5a2b;
    case 'S': return 0xf4c28a;
    case 'D': return 0x9ca3af;
    case 'T': return 0x4b5563;
    default: return 0;
    }
}

int
lt_emoji_art(uint32_t cp, const char *const **rows)
{
    for (size_t i = 0; i < sizeof(emoji_table) / sizeof(emoji_table[0]); i++) {
        if (emoji_table[i].cp == cp) {
            if (rows != NULL)
                *rows = emoji_table[i].rows;
            return 1;
        }
    }
    return 0;
}
''')
open("src/emoji.c","w").write("\n".join(c)+"\n")
print("wrote src/emoji.c", len(arts), "arts")
