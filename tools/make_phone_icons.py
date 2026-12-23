"""Makes src/phoneapp_icons.h, the phone app's icons, from Lucide's SVG files.

    npm pack lucide-static  (unpack it)      pip install svgelements
    python tools/make_phone_icons.py <lucide-static folder>/icons
"""
import re,sys,xml.etree.ElementTree as E,os
from svgelements import Path,Circle,Rect,Line,Polyline,Polygon,Ellipse,Arc,Move,Close,CubicBezier,QuadraticBezier
import svgelements as S
want=dict(Player='user-round',Weapons='crosshair',Vehicle='car-front',Teleport='map-pin',Spawner='package-plus',World='globe',NPC='scan-search',Visuals='eye',Creator='video',Spooner='move-3d',Sandbox='tornado',Mission='flag',Workshop='store',Addons='puzzle',Settings='settings-2',Favorites='star',Search='search',Shield='shield-check',Wanted='siren',Infinity='infinity',Noclip='ghost',Heal='heart-pulse',Clear='badge-check',Fix='wrench',Waypoint='navigation',Page='chevron-right',Left='chevron-left',Keyboard='keyboard')
out=['// Made by tools/make_phone_icons.py from Lucide (lucide.dev, ISC licence). 24 x 24, strokes only: M, L, C and Z, absolute.','#pragma once','','namespace phoneapp {','enum class Icon : unsigned char { None, '+', '.join(want)+' };','inline constexpr const char* kIconPaths[] = {"",']
f=lambda v:('%.2f'%v).rstrip('0').rstrip('.')
for k,n in want.items():
    p=os.path.join(sys.argv[1],n+'.svg')
    if not os.path.exists(p): sys.exit('no icon '+n+' in '+sys.argv[1])
    d=''
    for e in E.parse(p).getroot():
        t=e.tag.split('}')[1]; a=e.attrib; g=lambda x,d=0:float(a.get(x,d))
        if t=='path': q=Path(a['d'])
        elif t=='circle': q=Path(Circle(g('cx'),g('cy'),g('r')))
        elif t=='rect': q=Path(Rect(g('x'),g('y'),g('width'),g('height'),g('rx'),g('ry',a.get('rx',0))))
        elif t=='line': q=Path('M%s %sL%s %s'%(a['x1'],a['y1'],a['x2'],a['y2']))
        elif t in('polyline','polygon'):
            pts=re.findall(r'-?[\d.]+',a['points']); q=Path('M'+'L'.join('%s %s'%(pts[i],pts[i+1]) for i in range(0,len(pts),2))+('Z' if t=='polygon' else ''))
        elif t=='ellipse': q=Path(Ellipse(g('cx'),g('cy'),g('rx'),g('ry')))
        else: print('?',t); continue
        q.approximate_arcs_with_cubics()
        for s in q:
            if isinstance(s,Move): d+='M%s %s'%(f(s.end.x),f(s.end.y))
            elif isinstance(s,Close): d+='Z'
            elif isinstance(s,CubicBezier): d+='C%s %s %s %s %s %s'%tuple(map(f,(s.control1.x,s.control1.y,s.control2.x,s.control2.y,s.end.x,s.end.y)))
            elif isinstance(s,QuadraticBezier):
                a0,c,b=s.start,s.control,s.end; d+='C%s %s %s %s %s %s'%tuple(map(f,(a0.x+2/3*(c.x-a0.x),a0.y+2/3*(c.y-a0.y),b.x+2/3*(c.x-b.x),b.y+2/3*(c.y-b.y),b.x,b.y)))
            else: d+='L%s %s'%(f(s.end.x),f(s.end.y))
    out.append('    "%s",  // %s'%(d,n))
out+=['};','}  // namespace phoneapp','']
open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','src','phoneapp_icons.h'),'w').write('\n'.join(out))
