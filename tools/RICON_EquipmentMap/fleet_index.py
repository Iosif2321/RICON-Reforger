from html import escape
from pathlib import Path
from urllib.parse import quote

def write_station_index(fleet,plan,baseline):
    target=plan/'radio-atlas'
    target.mkdir(exist_ok=True)
    records=fleet['stations']
    def route(key,view='radio'):
        return '../prc163-modules/equipment-map.html'+('' if key=='prc163' else '?station='+quote(key))+'#'+view
    def anchor(key,name,view='radio'):
        return f'<a href="{escape(route(key,view),quote=True)}">{escape(name)}</a>'
    rows=[]
    def add(key,name,group,position,named,total):
        status='Эталон · игровой стенд' if key=='prc163' else ('Упоминание · ведомость открыта' if not total else ('Именованные изделия' if named else 'Проектная оснастка'))
        sheet='../prc163-modules/equipment-tree.svg' if key=='prc163' else 'sheets/'+key+'.svg'
        rows.append(f'<tr data-scope="{int(bool(named))}"><td>{anchor(key,name)}</td><td>{escape(group)}</td><td>{escape(position) or "—"}</td><td>{status}</td><td>{anchor(key,"Паспорт","node/radio")} · {anchor(key,"Дерево","tree/radio")} · <a href="{sheet}">SVG</a></td></tr>')
    add('prc163','AN/PRC-163 Falcon IV','Ручные · эталон','RAD-006',1,1)
    count_named=0;count_gaps=0
    for key,station in records.items():
        fields=[fleet['interfaces'][t] for t in station['slots']]
        named=sum(1 for f in fields for part in f['accepts'] if not part.startswith('~'))
        total=sum(len(f['accepts']) for f in fields)
        count_named+=bool(named);count_gaps+=not total
        add(key,station['name'],fleet['groups'][station['shape']],', '.join(station['rad']),named,total)
    shared=[]
    for part,ids in sorted(fleet['shared'].items()):
        entry=fleet['components'].get(part) or baseline[part]
        shared.append('<tr><td>'+escape(entry['name'])+'</td><td>'+escape(entry['model'])+'</td><td>'+
                      '<br>'.join(anchor(i,'AN/PRC-163' if i=='prc163' else records[i]['name'])+
                                 ' — '+escape(' → '.join(fleet['paths'][part][i])) for i in ids)+'</td></tr>')
    body=(Path(__file__).parent/'fleet-index.html').read_text('utf8')
    for key,value in {'@@COUNT@@':str(len(rows)),'@@NAMED@@':str(count_named+1),'@@GAPS@@':str(count_gaps),
                      '@@ROWS@@':'\n'.join(rows),'@@SHARED@@':'\n'.join(shared)}.items():
        body=body.replace(key,value)
    (target/'index.html').write_text(body,'utf8')
    return len(rows),count_named+1,count_gaps

