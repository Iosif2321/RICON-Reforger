"""Assemble the radio atlas from the same project sources used for its individual passports."""
import json
import re
from collections import defaultdict
from pathlib import Path

HERE=Path(__file__).resolve().parent
PROJECT=HERE.parents[1]
PLAN=PROJECT/'docs/plan/agy-comms'
FILES={'P':'RICON_US_PORTABLE_REFERENCES_RU.md','S':'RICON_US_STATION_REFERENCES_RU.md',
       'A':'RICON_REFORGER_ASSETS_TZ_RU.md','C':'RICON_RADIO_CAPABILITIES_RU.md',
       'U':'RICON_US_RADIO_UI_RU.md','R':'RICON_RADIO_MODEL_LIST_RU.md',
       'E':'../../evidence/E-web2-standards-cellular.md','Q':'../../req/REQ-radio-model-catalog.md'}
GROUPS={'knob':'Ручные · механическая настройка','handlcd':'Ручные · цифровое окно','keypad':'Ручные · клавиатура',
        'personal':'Персональные','datahand':'Персональные сетевые','packdial':'Ранцевые · механическая панель',
        'packdigital':'Ранцевые · цифровая панель','mesh':'Переносные сетевые узлы','vehicle':'Бортовые',
        'air':'Авиационные','rack':'Стоечные станции','case':'Полевые комплекты','dock':'Бортовые установки',
        'desktop':'Настольные трансиверы','relay':'Релейные станции','marine':'Морские ручные','satphone':'Спутниковые абонентские',
        'rescue':'Аварийные и спасательные','rx':'Настольные приёмники','rxhand':'Носимые приёмники'}
GENERIC={
 'whip':'Антенна станции','whip2':'Антенна второго тракта','remote':'Выносное антенное основание',
 'mobileant':'Антенна на носителе','feed':'Антенный фидер','headset':'Гарнитура оператора','ptt':'Выносная тангента',
 'handset':'Телефонная трубка','mic':'Микрофон оператора','phones':'Наушники','battery':'Батарейная сборка',
 'supply':'Комплект питания','dc':'Бортовой источник','bracket':'Монтажный кронштейн','clip':'Зажим на снаряжение',
 'frame':'Несущая рама ранца','pouch':'Подсумок станции','carry':'Комплект переноски','case':'Транспортный кейс',
 'straps':'Комплект ремней','cover':'Защитная крышка','stand':'Настольная опора','bag':'Мягкая сумка','rack':'Рама стойки',
 'terminal':'Терминал оператора','cable':'Кабель данных','ethernet':'Сетевой интерфейсный кабель','screen':'Экран оператора',
 'panel':'Выносная панель управления','unit':'Вставной радиоблок','sinrt':'Радиоблок SINCGARS соответствующего поколения','longwire':'Проволочная антенна исполнения F','rfhead':'Выносной радиоблок','amp':'Усилительный блок',
 'amp2':'Усилительный блок второго тракта','portable':'Съёмная рация','key':'Телеграфный ключ',
 'handcontrol':'Ручной пульт','console':'Настольная консоль','insert':'Защитный вкладыш','strap':'Плечевой ремень',
 'speaker':'Динамик рабочего места','pad':'Наушники гарнитуры','desk':'Компьютер сценария','storage':'Корпус для переноски'}
GENERIC_CHILD={'remote':('Антенна на выносе','whip'),'frame':('Плечевая оснастка','strap'),
 'case':('Вкладыш корпуса','insert'),'carry':('Подвес','strap'),'bag':('Подвес','strap'),
 'cable':('Компьютерная сторона','desk'),'ethernet':('Сетевой узел','desk')}
SRC={
'68':('Изготовитель адаптера 68AA','https://www.prc68.com/P/68AA.html'),
'77':('U.S. Army TM 11-5820-667-12, комплект PRC-77','https://www.radionerds.com/images/8/8a/TM_11-5820-667-12.pdf#page=18'),
'25':('U.S. Army TM 11-5820-498-12-HR, комплект PRC-25','https://www.radionerds.com/images/8/8c/TM_11-5820-498-12-HR.pdf'),
'vaa':('Thales, состав VAA и совместимость MBITR/JEM','https://www.thalesdsi.com/product/20-watt-vehicle-adapter-amplifier/'),
'kiv':('L3Harris, совместимые головные станции KIV-335A','https://www.l3harris.com/sites/default/files/2022-03/kiv-335a-isr-mission-module-spec-sheet.pdf'),
'pai':('L3Harris, совместимость RF-7912-PS001','https://www.l3harris.com/sites/default/files/2020-12/cs-tcom-rf-7912-ps00x-power-adapter-spec-sheet.pdf'),
'bat7':('L3Harris, семейство аккумуляторов 12500-2500','https://www.l3harris.com/sites/default/files/2020-09/cs-tcom-12500-2500-0x-smart-battery-handheld-radios-spec-sheet.pdf'),
'hm243':('Icom, HM-243 и применимые трансиверы','https://www.icomjapan.com/lineup/options/HM-243/'),
'f52':('Icom, принадлежности IC-F52D','https://www.icomjapan.com/lineup/products/IC-F52D/'),
'f34':('Icom, принадлежности IC-F3400D','https://www.icomjapan.com/lineup/products/IC-F3400D/'),
'f54':('Icom, принадлежности IC-F5400D','https://www.icomjapan.com/lineup/products/IC-F5400D/'),
'm94':('Icom, комплект IC-M94DE','https://www.icomjapan.com/uploads/support/brochures/download/IC-M94DE.pdf#page=2'),
'705':('Icom, комплект IC-705','https://www.icomjapan.com/lineup/products/IC-705/'),
'905':('Icom, разнесённая станция IC-905','https://www.icomjapan.com/lineup/products/IC-905/'),
'9700':('Icom, комплект IC-9700','https://www.icomjapan.com/lineup/products/IC-9700/'),
'fr53':('Icom, принадлежности IC-FR5300','https://www.icomjapan.com/lineup/products/IC-FR5300/'),
'tw':('TrellisWare, заводской каталог аксессуаров, стр. 36 PDF','https://device.report/m/61f5de9e750a9666adb4b1d9881837ee46509fd6fd0a191adba1e8486c463bdf.pdf#page=36'),
'160':('L3Harris, комплект AN/PRC-160(V), стр. 6','https://www.l3harris.com/sites/default/files/2021-02/cs-tcom-hms-modernization-solutions.pdf#page=6'),
'sin':('U.S. Army, поколения комплектов и состав SINCGARS','https://d2bdntqk0figt7.cloudfront.net/pubspdfs/TM-11-5820-890-10-8.pdf#page=22'),
'cva':('Thales, состав автомобильного адаптера AN/VRC-113','https://www.thalesdsi.com/wp-content/uploads/2020/10/Thales_ANVRC-113_50-Watt_Cradle-Vehicle_Adapter_V13_Data_Sheet_2020-10.pdf'),
'game':('Конфигурация мобильных стоек RICON','../../../examples/ricon-radio-hardware.json')}
SRC.update({
'mbbat':('Thales, аккумуляторы MBITR/JEM и совместимые зарядники','https://www.thalesdsi.com/wp-content/uploads/2018/12/MBITR_JEM_Battery_.pdf#page=2'),
'ru123':('Р-123М, техническое описание 1983 года','https://djvu.online/file/sydr7daMd6BVN'),
'6110':('Codan, принадлежности 6110-MP','https://www.dtccodan.com/assets/banners/Sentry-H-6110-MP-Product-Brochure-English-v6.pdf#page=2'),
'6120':('Codan, оснащение 6120-BM','https://www.dtccodan.com/assets/general-downloads/Datasheet_12-20325-EN_13-Sentry-H-6120-BM.pdf#page=6'),
'f1000':('Icom, принадлежности IC-F1000 и IC-F2000','https://www.icomjapan.com/lineup/products/IC-F1000/'),
'r30':('Icom, комплект IC-R30','https://www.icomjapan.com/lineup/products/117/'),
'r15':('Icom, комплект IC-R15','https://www.icomjapan.com/lineup/products/IC-R15/'),
'isat':('Icom, комплект IC-SAT100','https://www.icomjapan.com/lineup/products/1/'),
'fr5':('Icom, кассета и аксессуары FR5000/FR6000','https://www.icomjapan.com/lineup/products/IC-FR5000_NXDN/'),
'hr10':('Hytera, тангента SM16A1 и перечень совместимых изделий','https://www.hytera.com/eu/accessories.page/products_accessories_audio_sm16a1'),
'dr2x':('Yaesu, принадлежности DR-2X','https://www.yaesu.com/product-detail.aspx?CatName=Repeaters&Model=DR-2X'),
'pr104':('Каталог экземпляра PRC-104, основные секции','https://www.prc68.com/I/PRC104.shtml')})
SRC.update({
'prr':('Leonardo, PRR и два сменных блока PTT','https://electronics.leonardo.com/documents/16277707/18405464/PRR_LQ_mm07077_.pdf?t=1538987575003#page=2'),
'mpu':('Persistent Systems, Dual PTT для MPU5','https://www.persistentsystems.com/wp-content/themes/persistensystems/pdf/03EN205_Dual_PTT_Rev_C_.pdf#page=2'),
'nw':('Thales, SquadNet и устройства Nett Warrior','https://www.thalesdsi.com/wp-content/uploads/2026/10/Thales_Product_Catalog_SquadNet.pdf#page=2'),
'm158':('L3Harris, варианты питания AN/PRC-158','https://www.l3harris.com/sites/default/files/2021-01/cs-tcom-falcon-iv-an-prc-158-multi-channel-manpack-mcmp-datasheet.pdf#page=2'),
'm162':('Collins, принадлежности AN/PRC-162(V)1','https://prd-sc102-cdn.rtx.com/-/media/ca/product-assets/marketing/t/trunet/prc-162-guide_brochure.pdf?hash=35F82DCAA630AF2BB77F60F16EC5BB19&rev=-1&rid=56c45a5d1c97408aa54725b4ecea641c#page=11'),
'68bat':('Семейство PRC-68, коллекция и каталог адаптеров изготовителя','https://www.prc68.com/I/PRC68Batt.shtml')})
SRC.update({
'113':('Magnavox, ведомость комплекта AN/PRC-113(V)1/(V)3','https://www.artisantg.com/info/magnavox_rt_1319_urc_datasheet_2026119115216.pdf#page=4'),
'132':('U.S. Army TM 11-5820-1102-12, состав радиостанции','https://www.radiomanual.info/schemi/Surplus_NATO/AN-PRC-132_user_TM11-5820-1102-12_1992.pdf#page=19'),
'153':('Bren-Tronics, совместимость зарядного адаптера PRC-153','https://www.bren-tronics.com/bta-70774.html')})
SRC.update({
'r148':('Р-148, техническое описание 2.000.115 ТО, одиночный комплект','https://ru.djvu.online/file/iUT37RiZ0WeuM'),
'm3ar':('Rohde & Schwarz, бортовые блоки и пульт GB6500','https://scdn.rohde-schwarz.com/ur/pws/dl_downloads/dl_common_library/dl_brochures_and_datasheets/pdf_1/M3AR_bro_en_0758-1970-12_v0501.pdf#page=16')})
SRC['137f']=('U.S. Government Publishing Office, AN/PRC-137F, PDF стр. 128','https://www.govinfo.gov/content/pkg/GOVPUB-D101-PURL-LPS25699/pdf/GOVPUB-D101-PURL-LPS25699.pdf#page=128')
SRC['r107']=('Р-107М, 1.000.023 ТО, разделы 3 и 6.1','https://ru.djvu.online/file/nLUz7nfjCupCO')
SRC['vrframe']=('Rohde & Schwarz, SOVERON VR в монтажной раме, стр. 44','https://scdn.rohde-schwarz.com/ur/pws/dl_downloads/dl_common_library/dl_brochures_and_datasheets/pdf_1/M3TR_bro_en_5213-9228-12_v0700_120dpi.pdf#page=44')
DOC_ROWS={k:(PLAN/v).read_text('utf-8-sig').splitlines() for k,v in FILES.items()}

def plain(text):
    text=re.sub(r'\[([^\]]+)\](?:\[[^\]]+\]|\([^)]*\))',r'\1',text)
    return ' '.join(text.replace('**','').replace(chr(96),'').split())

def source(code):
    if code in SRC:return SRC[code]
    match=re.fullmatch(r'([PSACUREQ])(\d+)',code)
    if not match:raise ValueError(code)
    tag,num=match.groups()
    return (FILES[tag].replace('_RU.md','')+' · строка '+num, '../'+FILES[tag])

def read_row(code):
    if code.startswith('RAD'):
        num=int(code[3:])
        return next((('R'+str(i),l) for i,l in enumerate(DOC_ROWS['R'],1) if l.startswith(f'| RAD-{num:03d} |')))
    return code,DOC_ROWS[code[0]][int(code[1:])-1]

def table(name,cols):
    for line in (HERE/name).read_text('utf8').splitlines():
        if line.startswith('#') or not line.strip():continue
        cells=line.split('|')
        if len(cells)!=cols:raise ValueError((name,line))
        yield cells

def unique(vals):return list(dict.fromkeys(vals))

def build_fleet(base_nodes,catalog):
    components={};types={};stations={};child_slots={}
    origins={k:dict(re.findall(r'^\[([^]]+)\]:\s*(https?://\S+)', '\n'.join(rows),re.M)) for k,rows in DOC_ROWS.items()}
    for key,name,number,desc,refs in table('station-components.psv',5):
        components[key]={'name':name,'model':number,'desc':desc,'sources':[source(c) for c in refs.split()]}
    for key,label,cls,accepted,refs in table('station-interfaces.psv',5):
        types[key]={'label':label,'kind':cls,'accepts':accepted.split(),'refs':refs.split()}
    for key in ('data','power','mount','audio','panel','record'): assert key in types
    oracle=json.loads((PROJECT/'oracle/data/radio_model_catalog_v1.json').read_text('utf8'))
    oracle_ids={'prc68':'an_prc68','prc77':'an_prc77','r107m':'r107m','rf10':'rf10','r148':'r148','r148e':'r148e'}
    for key,name,shape,refs,tokens,note in table('stations.psv',6):
        assert key not in stations and shape in GROUPS,(key,shape)
        links=[]; provenance=[]; excerpts=[]; rad=[]
        for code in refs.split():
            code,row=read_row(code); tag=code[0];provenance.append(code)
            links.append(source(code))
            for label,url in re.findall(r'\[([^\]]+)\]\((https?://[^)\s]+)\)',row):links.append((plain(label),url))
            for label,ident in re.findall(r'\[([^\]]+)\]\[([^\]]+)\]',row):
                if ident in origins[tag]:links.append((label,origins[tag][ident]))
            cells=[plain(c) for c in row.strip('| ').split('|')]
            if tag=='R' and re.fullmatch(r'RAD-\d+',cells[0]):rad.append(cells[0])
            if len(cells)>=3:
                v=cells[2] if tag!='R' else cells[3]
                if v and v not in excerpts: excerpts.append(v.strip(' ·'))
        facts={}
        if key in oracle_ids:
            m=oracle['models'][oracle_ids[key]]
            for fact in m['facts']:
                if fact['quantity'] not in ('frequencyMHz','channelSpacingKHz','txPowerW'):continue
                lab={'frequencyMHz':'Полоса прототипа, МГц','channelSpacingKHz':'Шаг, кГц','txPowerW':'Мощность по источнику, Вт'}[fact['quantity']]
                val=fact['value'];val='–'.join(map(str,val)) if isinstance(val,list) else str(val)
                facts[lab]=val+' · '+fact.get('conditions','')+' · '+fact['locator']
                src=oracle['sources'][fact['sourceId']];links.append((src['title'],src['uri']))
        assignments=tokens.split()
        assert assignments and len(assignments)==len(set(assignments)),key
        for t in assignments:
            typ=types[t]
            for a in typ['accepts']:
                assert a.startswith('~') and a[1:] in GENERIC or a in components or a in base_nodes,(t,a)
            for ref in typ['refs']:
                if ref!='gap':links.append(source(ref))
        stations[key]=dict(name=name,shape=shape,slots=assignments,note=note,sourceRows=provenance,
                           facts=facts,records=excerpts,sources=unique(links),rad=unique(rad))
    # Each branch uses an independently identifiable component; a bag or a charger is never a radio port.
    child_slots.update({
      'a68':[['ANT','Внешняя антенна BNC',['bnc-ant'],'68']],
      'ab591':[['ANT','Секционная антенна',['at271'],'77']],
      'cy2562':[['BATT','Источник в ящике',['ba4386'],'77']],
      'bc251':[['BAY','Зарядное место',['bp306'],'m94']],
      'tw1460':[['BAY','Зарядное место',['tw1450'],'tw']],
      'vaa':[['RADIO','Место станции',['mbitr-unit','jem-unit'],'vaa']],
      'mb-chg':[['BAY','Зарядная позиция',['mbatt'],'mbbat']],
      'bc213':[['BAY','Аккумулятор',['bp279'],'f1000']],
      'bc223':[['BAY','Аккумулятор',['bp287'],'r30']],
      'bc241':[['BAY','Аккумулятор',['bp300'],'isat']],
      'codan2330':[['HEAD','Гарнитура консоли',['~headset'],'6120'],['KEY','Ключ оператора',['~key'],'6120']],
      'codan2340':[['MIC','Микрофон пульта',['~mic'],'6120'],['SPK','Динамик пульта',['~speaker'],'6120']],
      'cva113':[['RADIO','Место съёмной станции',['mbitr-unit','jem-unit'],'cva']],
      'mpu-ptt':[['HEAD','Гарнитура',['mpu-ear'],'mpu'],['USB','Пользовательский терминал',['~terminal'],'mpu']],
      'box162':[['BATT','Источник в отсеке',['bb2590'],'m162']],
      'r148box':[['BATT','Источник в отсеке',['r148cell'],'r148']],
      'r107frame':[['BATT','Позиция батарей в корпусе',['r107cell'],'r107']],
      'chg162':[['BAY1','Первое место',['bb2590'],'m162'],['BAY2','Второе место',['bb2590'],'m162']],
      'hri200':[['PC','Компьютер сценария',['~desk'],'dr2x']],
      'mbitr-unit':[['AUDIO','Оснастка съёмного аппарата',['~headset'],'']],
      'jem-unit':[['AUDIO','Оснастка съёмного аппарата',['~headset'],'']],
      'ic905head':[['RF','Антенное подключение',['~whip'],'905']],
      'usb160':[['PC','Рабочее место',['~desk'],'160']],
      'rk-ethernet':[['NET','Сценарный Ethernet',['eth-switch'],'game']],
      'rk-wifi':[['END','Сценарный получатель',['lan-client'],'game']],
      'rk-fiber':[['END','Сценарный получатель',['lan-client'],'game']],
      'rk-optical':[['END','Сценарный получатель',['lan-client'],'game']],
      'rk-satellite':[['END','Сценарный получатель',['lan-client'],'game']]})
    paths=defaultdict(dict)
    def trace(station,part,route,active):
        if part.startswith('~') or part in active:return
        assert part in components or part in base_nodes,part
        existing=paths[part].get(station)
        if existing is None or len(route)<len(existing):paths[part][station]=route
        children=child_slots.get(part,[])
        if part=='vaa' and 'va148' in stations[station]['slots']:
            children=[['TRAY','Монтажная рама',['mt6352'],'vaa']]
        for _,label,choices,ref in children:
            if not ref:continue
            parent=(components.get(part) or base_nodes[part])['name']
            for other in choices:trace(station,other,route+[parent,label],active|{part})
    for sid,station in stations.items():
        for token in station['slots']:
            profile=types[token]
            for part in profile['accepts']:
                if profile['refs']:trace(sid,part,[profile['label']],set())
    for part,route in {'pai':['PWR'],'battery7':['PWR'],'h250':['ADF','Совместимый аудиожгут'],'kiv-335a':['MSN']}.items():
        paths[part]['prc163']=route
    shared={k:sorted(v) for k,v in paths.items() if len(v)>1}
    return dict(stations=stations,groups=GROUPS,components=components,interfaces=types,
                generic=GENERIC,genericChildren=GENERIC_CHILD,childSlots=child_slots,
                sources={ref:source(ref) for typ in types.values() for ref in typ['refs'] if ref!='gap'}|SRC,
                shared=shared,paths={k:paths[k] for k in shared})

