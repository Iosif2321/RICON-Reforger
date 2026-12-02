from collections import defaultdict, deque
from hashlib import sha256
from fleet import build_fleet
from fleet_index import write_station_index
from pathlib import Path
import html
import json
import re
import textwrap
import xml.etree.ElementTree as ET

work = Path(__file__).resolve().parent
repo = work.parents[1]
folder = repo / 'docs/plan/agy-comms/prc163-modules'
reference_svg = work / 'reference-rev48.svg'
reference = json.loads((work/'reference-options.json').read_text('utf8'))
labels = {'port':'Интерфейс','ref':'Референс','doc':'Паспорт','game':'Стенд RICON','kit':'Комплект','design':'Проектная связь','limit':'Ограничение'}
colors = {'port':'#334f66','ref':'#61758e','doc':'#087b86','game':'#177447','kit':'#8c6b24','design':'#9053ad','limit':'#bb4638'}
nodes = {}
index = (folder/'README.md').read_text('utf8')
groups = {}
use = {}
group = ''
for line in index.splitlines():
    if line.startswith('### '): group = line[4:]
    row = re.match(r'\| \[.+?\]\(([\w-]+)\.md\) \| (.+?) \|',line)
    if row:
        groups[row[1]], use[row[1]] = group, row[2]

def plain(s):
    return re.sub(r'\[([^\]]+)\]\([^)]+\)',r'\1',s).replace('**','').replace(chr(96),'')

def make(key, name, category, description, file, fields=None, sources=None):
    if key in nodes: raise ValueError(key)
    nodes[key] = dict(id=key,name=name,short=name,category=category,desc=plain(description),file=file,
                      fields=fields or {},sources=sources or [],passport=key in groups)

for key,group in groups.items():
    src = (folder/(key+'.md')).read_text('utf8')
    paras = src.split('\n\n')
    fields = {a:plain(b) for a,b in re.findall(r'^\| (Порты и назначение|Одновременная работа и ограничения|Технические характеристики) \| (.*?) \|$',src,re.M)}
    fields['Поведение в RICON'] = plain(next(x for x in paras if x.startswith('**Поведение в RICON.**'))).removeprefix('Поведение в RICON. ')
    links = re.findall(r'\[([^\]]+)\]\((https://[^)]+)\)',src)
    make(key,paras[0].removeprefix('# '),group,paras[1],key+'.md',fields,links)
for row in (work/'nodes.txt').read_text('utf8').splitlines():
    key,name,category,description=row.split('|')
    make(key,name,category,description,'../RICON_AN_PRC_163_RU.md')
parts = []
for line in (folder/'connections.md').read_text('utf8').splitlines():
    cols=line.strip('|').split('|')
    if line.startswith('| ') and len(cols)==3 and cols[0].strip() not in ('Деталь','---'):
        parts.append([plain(s.strip()) for s in cols])
part_ids='c-dual c-audiop c-legacy c-service c-usb c-fast c-clone c-kdu c-kdulong c-eud c-dagr c-nav c-v60 c-kvl c-tether star-pan-radio-adapters c-mc c-spkaudio c-spkdc c-jugg protect carry car-supply amp-mount car-rf kdu-mount car-mount'.split()
assert len(parts)==len(part_ids)
for key,(name,ends,effect) in zip(part_ids,parts):
    if key in nodes: continue
    make(key,name,'Принадлежности',ends,'connections.md',{'Назначение соединения':effect})
display=json.loads((folder/'equipment-names.json').read_text('utf8'))
assert set(display)==set(nodes), set(display)^set(nodes)
for key,n in nodes.items():
    n['previousName']=n['name']
    n.update(display[key])
    n['short']=n['name']+' · '+key if key in ('RF1','RF2','ADF','DATA','MSN','PWR') else n['name']
catalog=json.loads((folder/'equipment-ports.json').read_text('utf8'))
for n in nodes.values():
    if n['id'] in ('ant-tripod','ant-bag','headset-x5','memory-card','intercom-handset','cradle-bracket','pan-split','gps-mount','nav-pc','gps-copy','usb-load'):
        n['file']='equipment-interfaces.md'
    if not n['sources'] and n['file']=='equipment-interfaces.md':
        n['fields']['Основание']='См. раздел «Основания для дополнительных ветвей» в документе проекта.'

# Validate reusable port contracts before writing either published diagram.
interfaces=catalog['interfaces']
devices=catalog['devices']
known=set(nodes) | {'g457','g458','g480','peer163','secondary-intercom','drawnCharger'}
assert catalog['schema']==1
for key,profile in interfaces.items():
    assert profile['connectorFamily'] in catalog['connectorFamilies'],key
    assert len(set(profile['accepts']))==len(profile['accepts']) and set(profile['accepts'])<=known,key
def resolve_slots(host,chain=()):
    if host in chain: raise ValueError(f'Cyclic port profile for {host}')
    row=devices[host]
    inherited=resolve_slots(row['inherits'],chain+(host,)) if 'inherits' in row else {}
    excluded=set(row.get('omit',[]))
    assert excluded<=inherited.keys(),host
    result={k:v for k,v in inherited.items() if k not in excluded}
    for slot in row.get('slots',[]):
        key=slot['key']
        assert key not in result and slot['type'] in interfaces,(host,key)
        assert set(slot.get('only',[]))<=set(interfaces[slot['type']]['accepts']),(host,key)
        assert set(slot.get('typeByRootPort',{}).values())<=interfaces.keys(),(host,key)
        assert set(slot.get('occupiedFrom',[]))<=known,(host,key)
        result[key]=slot
    return result
for k in devices:
    assert k in known,k
    resolve_slots(k)
edges=[]
for line in (work/'edges.txt').read_text('utf8').splitlines():
    data=(line.split('|')+['',''])[:6]
    u,v,kind,label,slot,note=data
    assert u in nodes and v in nodes and kind in labels,(u,v)
    edges.append(dict(u=u,v=v,k=kind,label=label,slot=slot,note=note))
assert groups and len({(e['u'],e['v']) for e in edges})==len(edges)
out=defaultdict(list)
for e in edges: out[e['u']].append(e)
parent={'radio':None}
q=deque(['radio'])
while q:
    u=q.popleft()
    for e in out[u]:
        if e['v'] not in parent and e['k']!='limit':
            parent[e['v']]=u
            q.append(e['v'])
assert set(parent)==set(nodes), set(nodes)-set(parent)

# Only declarative drawing marks from the supplied image may enter the offline sheet.
raw=reference_svg.read_bytes()
source=ET.fromstring(raw)
allowed_tags=set('svg defs pattern rect text g path line polyline circle'.split())
allowed_attrs=set('id viewBox role aria-label class x y x1 y1 x2 y2 width height rx cx cy r d points fill fill-opacity stroke stroke-width stroke-dasharray font-family font-size font-weight text-anchor patternUnits data-port'.split())
for element in source.iter():
    assert element.tag.split('}')[-1] in allowed_tags
    for attr,val in element.attrib.items():
        assert attr in allowed_attrs and ('url(' not in val or re.fullmatch(r'url\(#[\w-]+\)',val)), (attr,val)
    if element.get('data-port'):
        element.set('tabindex','0')
        element.set('role','button')
        element.set('aria-label','Открыть '+nodes[element.get('data-port')]['name'])
source.set('xmlns','http://www.w3.org/2000/svg') if not source.tag.startswith('{') else None
ET.register_namespace('','http://www.w3.org/2000/svg')
drawing=ET.tostring(source,encoding='unicode')
options=reference['options']
assert set(options)=={'ADF','DATA','RF1','RF2','MSN','PWR'}
assert all(opts and opts[-1]['id']=='NONE' for opts in options.values())
assert sha256(raw).hexdigest()==reference['sourceHashes']['RICON_AN_PRC_163_RICON_DEV_rev48.svg']

escape=html.escape
def txt(x,y,s,size=13,fill='#173147',weight=400,more=''):
    return f'<text x="{x}" y="{y}" font-family="Segoe UI,Arial,sans-serif" font-size="{size}" fill="{fill}" font-weight="{weight}" {more}>{escape(s)}</text>'
def rect(x,y,w,h,fill,stroke='none',radius=0):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{radius}" fill="{fill}" stroke="{stroke}"/>'
def line(x,y,x2,y2,c,more=''):
    return f'<path d="M{x} {y} L{x2} {y2}" fill="none" stroke="{c}" {more}/>'
def link_open(id,via=None):
    p=[]
    ancestor=via
    while ancestor:
        p.insert(0,ancestor)
        ancestor=parent[ancestor]
    path='/'.join(p+[id]) if id not in p else id
    context=f' data-via="{via}"' if via else ''
    return f'<a data-node="{id}"{context} href="equipment-map.html#node/{path}" aria-label="{escape(nodes[id]["name"],quote=True)}"><title>{escape(nodes[id]["name"])}</title>'
branches=['RF1','RF2','ADF','DATA','MSN','PWR','KIT']
palette={'RF1':'#8b6828','RF2':'#936d11','ADF':'#24678b','DATA':'#157d79','MSN':'#8857a9','PWR':'#ab5c34','KIT':'#53667e'}
def listing(top):
    rows=[]
    def visit(u,depth):
        for e in out[u]:
            v=e['v']
            full=parent[v]==u
            rows.append((depth,e,full))
            if full: visit(v,depth+1)
    visit(top,0)
    return rows
# Three parallel sheet columns; shared objects keep a single identity and reappear as jump references.
cols=[['RF1','RF2','MSN','PWR'],['DATA'],['ADF','KIT']]
width=1710; colw=548; rowh=42
heights={p:64+rowh*len(listing(p))+14 for p in branches}
height=280+max(sum(heights[p]+18 for p in col) for col in cols)+35
svg=[f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" role="img" aria-labelledby="netTitle"><title id="netTitle">Дерево оборудования AN/PRC-163</title>', rect(0,0,width,height,'#f1f4f4'),rect(0,0,width,112,'#132f41'),txt(26,35,'RICON     /     RADIO TRAINING',15,'#a1cecd',600),txt(26,83,'AN/PRC-163   /   Дерево оборудования',35,'#ffffff',600),txt(1300,44,'ПАСПОРТНАЯ СХЕМА    ·    REV 48',16,'#a1cecd',600),txt(1300,74,f'{len(nodes)} узлов   /   {len(edges)} связей',18,'#ffffff'),link_open('radio'),txt(26,146,'Радиостанция ↗',18,'#173147',700),'</a>',txt(248,145,'↗  повтор узла     ·     Название открывает прибор и его связи',15,'#516579')]
for j,(kind,word) in enumerate([('game','стенд'),('doc','паспорт'),('kit','комплект'),('design','проект'),('limit','ограничение'),('ref','референс')]):
    x=865+j*135;svg.extend([rect(x,134,8,8,colors[kind]),txt(x+15,145,word,13,colors[kind],600)])
edges_drawn=0
svg.extend([line(111,150,111,182,'#69838e'),line(111,182,1555,182,'#69838e')])
for i,port in enumerate(branches):
    cx=111+i*240
    title={'RF1':'Антенна A · RF1','RF2':'Антенна B · RF2','ADF':'Аудио · ADF','DATA':'Данные · DATA',
           'MSN':'Сменный модуль · MSN','PWR':'Питание · PWR','KIT':'Монтаж / сервис'}[port]
    svg.extend([line(cx,182,cx,202,'#69838e'),link_open(port,'radio'),rect(cx-102,202,204,36,'#ffffff','#c2d0d5',5),
                txt(cx,225,title,14,palette[port],650,'text-anchor="middle"'),'</a>'])
for colno,col in enumerate(cols):
    x=20+colno*562;y=265
    for top in col:
        base=y; tone=palette[top];rows=listing(top)
        svg.extend([f'<g id="branch-{top}">',rect(x,y,colw,heights[top],'#ffffff','#c2d0d5',7),rect(x+1,y+1,6,56,tone),link_open(top),txt(x+18,y+34,nodes[top]['name'],20,tone,650),'</a>',txt(x+colw-20,y+33,str(len(rows)),14,'#5d7080',500,'text-anchor="end"')])
        starts={-1:y+50}
        for depth,e,full in rows:
            key=e['v'];pos=x+20+depth*18;y+=rowh if starts.get('has') else 64; starts['has']=True
            cy=y+13; parent_y=starts[depth-1]
            svg.extend([line(pos, parent_y,pos,cy,'#c6d3d8'),line(pos,cy,pos+9,cy,'#a5bac1'),link_open(key,e['u']),rect(pos+9,y-4,colw-(pos-x)-20,38,'#f4f8f8' if full else '#fafbfc','none',4)])
            prefix='' if full else '↗  ';title=prefix+nodes[key]['short']
            svg.append(txt(pos+17,y+12,title,14,'#173147',630 if full else 450))
            model=nodes[key]['model']
            caption=(textwrap.shorten(model, width=31, placeholder='…')+'   /   ' if model else '')+labels[e['k']]+'  ·  '+e['label']
            caption=textwrap.shorten(caption,width=max(48, int((colw-depth*18-56)/6.7)),placeholder='…')
            svg.extend([txt(pos+17,y+28,caption,11,colors[e['k']]),'</a>'])
            starts[depth]=cy+13;edges_drawn+=1
        svg.append('</g>');y=base+heights[top]+18
assert edges_drawn+len(branches)==len(edges)
svg.append('</svg>');poster=''.join(svg)
(folder/'equipment-tree.svg').write_text(poster,encoding='utf8')
data=dict(fleet=build_fleet(nodes,catalog),portCatalog=catalog,nodes=nodes,edges=edges,parent=parent,labels=labels,options=options,
          referenceHashes=reference['sourceHashes'])
template=(work/'template.html').read_text('utf8')
template=template.replace('@@FLEET@@',(work/'fleet-view.js').read_text('utf8'))
template=template.replace('@@ASSEMBLY_CSS@@',(work/'assembly.css').read_text('utf8'))
template=template.replace('@@ASSEMBLY_JS@@','\n'.join((work/f).read_text('utf8') for f in ('assembly.js','fleet-housing.js','assembly-render.js')))
for key,value in {'@@RADIO@@':drawing,'@@POSTER@@':poster,'@@JSON@@':json.dumps(data,ensure_ascii=False,separators=(',',':')).replace('<',r'\u003c')}.items():
    assert template.count(key)==1
    template=template.replace(key,value)
(folder/'equipment-map.html').write_text(template,encoding='utf8')
print('Station profiles, named equipment, source-only records:',*write_station_index(data['fleet'],folder.parent,nodes))
print(f'{len(nodes)} nodes; {len(edges)} edges; {len(groups)} passports; {len(parts)} accessory rows; {len(template.encode())} bytes; poster {width}x{height}')
