"""Render dmg background + mock PNGs. Usage: python3 make.py (run from repo root)."""
from PIL import Image, ImageDraw, ImageFont
import glob
W,H=660,400
APP=(180,170); APPS=(480,170)   # icon centres (dmgbuild icon_locations)
ICON=128; ACCENT=(0x2a,0x69,0xad); ACCENT2=(0x6a,0xa6,0xe0)
def font(sz):
    for p in glob.glob("/usr/share/fonts/**/*.ttf",recursive=True):
        if any(n in p for n in("Inter-Regular","DejaVuSans.ttf","Roboto-Regular")): return ImageFont.truetype(p,sz)
    return ImageFont.load_default()
def lerp(a,b,t): return tuple(int(a[i]+(b[i]-a[i])*t) for i in range(3))
def bg(opt,s):
    im=Image.new("RGB",(W*s,H*s))
    d=ImageDraw.Draw(im)
    for y in range(H*s):
        t=y/(H*s)
        c=(lerp((250,250,252),(232,234,240),t) if opt=="a" else lerp((24,52,92),(14,26,48),t))
        d.line([(0,y),(W*s,y)],fill=c)
    fg=(70,74,84) if opt=="a" else (232,240,250)
    ac=(110,116,130) if opt=="a" else ACCENT2
    # arrow
    y=APP[1]*s; x0=(APP[0]+ICON//2+28)*s; x1=(APPS[0]-ICON//2-28)*s
    d.line([(x0,y),(x1,y)],fill=ac,width=2*s)
    d.line([(x1-10*s,y-9*s),(x1,y),(x1-10*s,y+9*s)],fill=ac,width=2*s,joint="curve")
    f=font(15*s); t="Drag Oriel to Applications"
    w=d.textlength(t,font=f); d.text(((W*s-w)/2,300*s),t,font=f,fill=fg)
    # Applications folder glyph (placeholder; Finder draws the real one on top)
    cx,cy=APPS[0]*s,APPS[1]*s; r=ICON*s//2
    fc=ACCENT2 if opt=="b" else (92,160,226)
    d.rounded_rectangle([cx-r+8*s,cy-r*0.62,cx-r*0.1,cy-r*0.3],radius=6*s,fill=lerp(fc,(0,0,0),0.15))
    d.rounded_rectangle([cx-r+8*s,cy-r*0.5,cx+r-8*s,cy+r*0.72],radius=10*s,fill=fc)
    d.text((cx-d.textlength("A",font=font(44*s))/2,cy-r*0.12),"A",font=font(44*s),fill=(255,255,255))
    return im
def mock(opt,s):
    im=bg(opt,s); icon=Image.open("packaging/icons/oriel-1024.png").convert("RGBA").resize((ICON*s,ICON*s),Image.LANCZOS)
    im.paste(icon,((APP[0]-ICON//2)*s,(APP[1]-ICON//2)*s),icon)
    return im
def labelled(opt):
    s=2; im=mock(opt,s); d=ImageDraw.Draw(im); f=font(12*s)
    for name,(x,y) in(("Oriel",APP),("Applications",APPS)):
        w=d.textlength(name,font=f); d.text((x*s-w/2,(y+ICON//2+10)*s),name,font=f,fill=(255,255,255) if opt=="b" else (30,30,30))
    # title bar
    out=Image.new("RGB",(W*s,(H+28)*s),(236,236,236)); out.paste(im,(0,28*s))
    ImageDraw.Draw(out).text((W*s/2-40*s,6*s),"Oriel 0.2.2",font=font(13*s),fill=(60,60,60))
    return out
for o in "ab":
    bg(o,1).save(f"mockups/dmg/background-{o}.png"); bg(o,2).save(f"mockups/dmg/background-{o}@2x.png")
    labelled(o).save(f"mockups/dmg/mock-{o}.png")
