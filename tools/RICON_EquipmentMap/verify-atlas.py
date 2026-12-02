"""Verify the documented inventory, reusable modules, and published offline drawings."""
import json
import re
import sys
import xml.etree.ElementTree as ET
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

folder=Path(__file__).resolve().parents[2]/'docs/plan/agy-comms'
reference=folder/'prc163-modules/equipment-map.html'
atlas=folder/'radio-atlas'
m=json.loads(re.search(r'<script id="model" type="application/json">(.*?)</script>',reference.read_text('utf8'),re.S)[1])
fleet=m['fleet']; records=fleet['stations']
# Independent set of radio rows in the source catalogues; equipment-only rows have their own passports.
required={'P'+str(i) for i in [*range(20,38),*range(43,56),63,64,65,*range(73,79)]}
required.update('S'+str(i) for i in [*range(11,21),24,25,38,39,*range(45,50),*range(58,66),84])
required.update('R'+str(i) for i in [*range(29,41),*range(48,53)])
required.update('A'+str(i) for i in [*range(205,217),*range(237,241),*range(248,251),*range(383,390),400,401,
                                         *range(554,565),575,576,578,*range(630,638),656,660,661,669,*range(733,740),749,778,780,781,782,785])
seen={row for station in records.values() for row in station['sourceRows']}|{'P36','R34','A384'}
assert required<=seen,required-seen
assert len(set(s['name'] for s in records.values()))==len(records)
for key,s in records.items():
    assert s['slots'] and s['sources'],key
    for _,url in s['sources']:
        parts=urlsplit(url)
        assert parts.scheme in ('http','https') or (reference.parent/unquote(parts.path)).is_file(),(key,url)
class Links(HTMLParser):
    def __init__(self):
        super().__init__();self.urls=[]
    def handle_starttag(self,tag,attrs):
        if tag=='a':self.urls.append(dict(attrs)['href'])
index=Links();index.feed((atlas/'index.html').read_text('utf8'))
found={};sheet_links=set()
for url in index.urls:
    u=urlsplit(url)
    if not u.path:continue
    dest=atlas/unquote(u.path)
    if '--before-export' not in sys.argv or dest.suffix!='.svg':assert dest.is_file(),dest
    if u.path.startswith('sheets/'):sheet_links.add(Path(u.path).stem)
    if 'station' in parse_qs(u.query):found.setdefault(parse_qs(u.query)['station'][0],set()).add(u.fragment)
assert set(found)==set(records) and sheet_links==set(records)
assert all({'radio','node/radio','tree/radio'}<=views for views in found.values())
for part,paths in fleet['paths'].items():
    assert len(paths)>1 and set(paths)==set(fleet['shared'][part])
    assert part in fleet['components'] or part in m['nodes'],part
    assert all(path for path in paths.values())
if '--before-export' not in sys.argv:
    for key in records:
        sheet=ET.parse(atlas/'sheets'/(key+'.svg')).getroot()
        assert sheet.find('{*}title').text.startswith(records[key]['name']),key
        assert not list(sheet.iter('{http://www.w3.org/2000/svg}script'))
        for el in sheet.iter('{http://www.w3.org/2000/svg}a'):
            link=urlsplit(el.attrib['href'])
            assert (atlas/'sheets'/link.path).resolve()==reference.resolve() and parse_qs(link.query).get('station')==[key] and link.fragment.startswith('node/'),(key,link)
print('Verified',len(records)+1,'station profiles,',len(required),'source rows and',len(fleet['shared']),'cross-model component types.')

