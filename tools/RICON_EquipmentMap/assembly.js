/* Редактор сборки рисунка; экземпляры дерева независимы от справочного графа. */
(() => {
"use strict";
const ns="http://www.w3.org/2000/svg", page=$("radioPage"), viewport=$("assemblyViewport"), paper=$("assemblyPaper");
const rootOrder=D.assemblyPorts||["RF1","RF2","ADF","DATA","MSN","PWR"];
const tones={RF1:"#9a5729",RF2:"#94602b",ADF:"#166a91",DATA:"#096f72",MSN:"#86579b",PWR:"#a04738",KIT:"#726644"};
const variants={
  g457:["Радиоадаптер классического хаба, исполнение Red","star-pan-radio-adapters","Glenair TS8-457"],
  g458:["Радиоадаптер классического хаба, исполнение Black","star-pan-radio-adapters","Glenair TS8-458"],
  g480:["Радиоадаптер хаба нового поколения","star-pan-radio-adapters","Glenair TS8-480"],
  peer163:["Вторая рация с адаптером хаба","radio","AN/PRC-163"],
  drawnCharger:["Зарядное место на исходном чертеже","charger","RF-5853 · rev48"],
  "secondary-intercom":["Дополнительный переговорный блок","invisio-intercom","INVISIO Intercom"]
};
const card=id=>(D.library||N)[variants[id]?.[1]||id];
const full=id=>variants[id]?.[0]||card(id).name;
const short=id=>full(id);
const model=id=>variants[id]?.[2]||card(id).model;
const purpose=id=>card(id).purpose;
const catalog=D.portCatalog;
const ports={};
function useInterface(spec,index=spec.type){
  const type=catalog.interfaces[index];
  if(!type)throw Error("Неизвестный тип порта "+index);
  const allow=spec.only||type.accepts;
  if(allow.some(id=>!type.accepts.includes(id)||!card(id)))throw Error("Несовместимый профиль "+index);
  return {...spec,type:index,devices:allow,help:type.note||""};
}
function loadPorts(host,seen=new Set()){
  if(ports[host])return ports[host];
  const entry=catalog.devices[host];if(!entry)return [];
  if(seen.has(host))throw Error("Цикл наследования портов "+host);
  seen.add(host);
  if(entry.inherits&&!catalog.devices[entry.inherits])throw Error("Неизвестный профиль прибора "+entry.inherits);
  const base=entry.inherits?loadPorts(entry.inherits,seen):[];
  const result=base.filter(s=>!(entry.omit||[]).includes(s.key)).concat((entry.slots||[]).map(s=>useInterface(s)));
  if(new Set(result.map(s=>s.key)).size!==result.length)throw Error("Повтор позиции "+host);
  return ports[host]=result;
}
Object.keys(catalog.devices).forEach(id=>loadPorts(id));
function ownerIdByPath(path){
  let n=root;for(const k of path.split(".").filter(Boolean)){n=n?.children[k];if(!n)return ""}return n?.id||"";
}
function portsFor(device,path="",parentId){
  if(parentId===undefined)parentId=ownerIdByPath(path.split(".").slice(0,-1).join("."));
  const key=path.split(".").reverse().find(k=>rootOrder.includes(k));
  return (ports[device]||[]).filter(s=>!s.occupiedFrom?.includes(parentId)).map(s=>s.typeByRootPort?.[key]?useInterface(s,s.typeByRootPort[key]):s);
}


const storageKey=D.station?"ricon.equipment.station."+D.station.id+".v1":"ricon.equipment.rev48.assembly.v1";
const instance=id=>({id,children:{}});
function initial(){const n=instance("radio");if(D.station)return n;for(const [key,id] of [["RF1","ant-long"],["RF2","ant-wear"],["PWR","drawnCharger"]])n.children[key]=instance(id);return n}
function clean(raw,id,depth=0,path="",parentId=""){
  if(!raw||raw.id!==id||depth>14)return null;
  const n=instance(id);
  for(const s of portsFor(id,path,parentId)){const c=raw.children?.[s.key];if(c&&(s.devices.includes(c.id)||(id==="radio"&&s.key==="PWR"&&c.id==="drawnCharger"))){const child=clean(c,c.id,depth+1,path?path+"."+s.key:s.key,id);if(child)n.children[s.key]=child}}
  return n;
}
let root=initial();
try{root=clean(JSON.parse(localStorage.getItem(storageKey)),"radio")||initial()}catch(_){}
const firstSlot=D.station?rootOrder[0]:"ADF";
let selected=firstSlot,history=[],scale=1,autoFit=true,fullFit=false,layout={},portMarks={},bounds={x:0,y:0,w:1,h:1};
const split=s=>s.split(".");
function lookup(path){
  let owner=root;
  for(const key of split(path).slice(0,-1)){owner=owner.children[key];if(!owner)return null}
  const key=split(path).at(-1),s=portsFor(owner.id,split(path).slice(0,-1).join(".")).find(x=>x.key===key);return s?{owner,s,child:owner.children[key]}:null;
}
function save(){try{localStorage.setItem(storageKey,JSON.stringify(root))}catch(_){}}
function remember(){history.push({root:JSON.stringify(root),selected});if(history.length>25)history.shift()}
function replace(path,id){
  const at=lookup(path);if(!at||(id&&!at.s.devices.includes(id))||at.child?.id===id||(!id&&!at.child))return;
  let station=root,walk=root;
  for(const key of split(path).slice(0,-1)){walk=walk.children[key];if(walk.id==="peer163")station=walk}
  if((id==="cradle"&&station.children.MSN)||(at.s.key==="MSN"&&id&&station.children.PWR?.children.cradle)){
    $("assemblyFeedback").textContent="Ложемент и пристыкованный модуль MSN занимают общее место. Сначала снимите установленное устройство.";return;
  }
  remember();if(id)at.owner.children[at.s.key]=instance(id);else delete at.owner.children[at.s.key];
  selected=path;save();render(true);
  $("assemblyFeedback").textContent=id?"Установлено: "+full(id):"Устройство и его дочерние подключения сняты.";
  if(window.innerWidth<=760)viewport.scrollIntoView({block:"start"});
}
function activate(path,bring=true){
  if(!lookup(path))return;selected=path;$("assemblyFeedback").textContent="";render(false);
  if(bring)reveal(path);
  if(window.innerWidth<=760)$("assemblyInspector").scrollIntoView({block:"start"});
}
function tally(n){return Object.values(n.children).reduce((c,v)=>c+1+tally(v),0)}
function element(tag,attributes={},parent){
  const n=document.createElementNS(ns,tag);for(const [k,v] of Object.entries(attributes))n.setAttribute(k,v);
  if(parent)parent.append(n);return n;
}
function strokePath(g,d,attrs={}){return element("path",{d,fill:"none",stroke:"#395365","stroke-width":1.8,"stroke-linecap":"round","stroke-linejoin":"round",...attrs},g)}
function box(g,x,y,w,h,attrs={}){return element("rect",{x,y,width:w,height:h,rx:4,fill:"#f1f5f6",stroke:"#4c6372","stroke-width":1.4,...attrs},g)}
function dot(g,x,y,r,attrs={}){return element("circle",{cx:x,cy:y,r,fill:"#fff",stroke:"#45606e","stroke-width":1.4,...attrs},g)}
function label(g,x,y,text,size=12,attrs={}){const t=element("text",{x,y,"font-family":"Segoe UI,Arial,sans-serif","font-size":size,fill:"#183748",...attrs},g);t.textContent=text;return t}
function action(g,path,description){
  g.setAttribute("class","assembly-target");g.setAttribute("role","button");g.setAttribute("tabindex","0");g.setAttribute("aria-label",description);g.setAttribute("data-assembly-slot",path);
  element("title",{},g).textContent=description;
}
function glyph(g,id){
  if(D.station)id=familyGlyph(id);
  const shell={fill:"#d8e3e5",stroke:"#2d4759","stroke-width":2.1};
  if(id==="headset-x5"||id==="earbuds"){
    box(g,9,10,12,10,{...shell,rx:5});box(g,35,10,12,10,{...shell,rx:5});
    strokePath(g,"M15 20 V29 Q15 37 28 40 Q41 37 41 29 V20 M28 40 V53");
  }else if(id==="memory-card"){
    strokePath(g,"M13 11 H35 L43 19 V49 H13 Z",{fill:"#d8e3e5"});
    for(let i=0;i<5;i++)strokePath(g,"M"+(17+4*i)+" 14 v8");
    strokePath(g,"M18 33 h17 M18 39 h11");
  }else if(id==="ant-remote"){
    box(g,9,10,26,34,{...shell,rx:4});box(g,16,5,12,8,shell);
    strokePath(g,"M13 21 H31 M13 30 H31 M22 44 Q23 53 34 49 L44 37");
    box(g,41,31,9,8,shell);
  }else if(id==="ant-tripod"){
    dot(g,28,21,4,shell);strokePath(g,"M28 10 V21 L9 50 M28 21 L46 50 M28 21 V54");
  }else if(id==="ant-bag"||id==="carry"){
    box(g,5,21,47,29,{...shell,rx:7});strokePath(g,"M19 21 V17 Q19 11 28 11 Q37 11 37 17 V21 M10 30 h37");
  }else if(id.startsWith("headset")){
    strokePath(g,"M8 40 V28 C8 3 48 3 48 28 V40",{stroke:"#213e50","stroke-width":5});
    strokePath(g,"M12 30 V26 C12 9 44 9 44 26 V30",{stroke:"#81a3ab"});
    box(g,3,29,12,20,{...shell,rx:5});box(g,42,29,12,20,{...shell,rx:5});
    if(id!=="earbuds"){strokePath(g,"M49 49 Q49 55 31 52");box(g,26,50,8,4,{fill:"#344f5c"})}
    if(id==="headset-02")strokePath(g,"M12 48 Q18 57 19 60 H27",{stroke:"#188284"});
  }else if(id.startsWith("ant-")){
    if(id==="ant-wear"){strokePath(g,"M15 50 Q24 44 26 36 L39 13",{"stroke-dasharray":"3 3"});box(g,33,5,11,16,shell)}
    else if(id==="ant-sat"){strokePath(g,"M6 16 Q21 49 47 29 L6 16 M27 36 L24 50 M13 52 H39");strokePath(g,"M26 27 L33 17")}
    else{strokePath(g,"M23 45 L"+(id==="ant-long"?"34 4":"31 15"),{stroke:"#354c5d","stroke-width":4});box(g,18,44,12,9,shell)}
  }else if(["g457","g458","g480","side-adapter","ethernet-gps","ethernet-socket","ethernet-plug"].includes(id)){
    strokePath(g,"M2 32 H12 M44 30 H54");box(g,10,14,30,31,{...shell,rx:3});box(g,15,19,19,17,{fill:"#f5f9fa"});
    for(let i=0;i<3;i++)strokePath(g,"M17 "+(23+i*4)+" h12");dot(g,38,12,3);box(g,42,25,9,10,shell);if(id==="ethernet-gps")strokePath(g,"M27 45 V53 H45");
  }else if(id.startsWith("star-pan")||id.includes("switch")||id.includes("intercom")||id==="mc3000i"){
    box(g,6,9,43,39,shell);box(g,12,16,30,22,{fill:"#91a6aa"});for(const x of [12,22,32,42]){box(g,x-3,5,6,7);box(g,x-3,46,6,8)}strokePath(g,"M16 22 h21 M16 27 h21 M16 32 h13");
  }else if(id==="h250"||id==="intercom-handset"){strokePath(g,"M13 46 Q28 38 38 17",{stroke:"#385565","stroke-width":7});box(g,4,36,16,13,{...shell,rx:6});box(g,32,7,17,14,{...shell,rx:6})}
  else if(id==="lapel"||id==="invisio-v60"){box(g,11,7,34,41,{...shell,rx:7});for(let i=0;i<4;i++)strokePath(g,"M18 "+(16+i*4)+" h19");box(g,8,22,4,14);strokePath(g,"M27 49 q0 7 11 8")}
  else if(id==="speaker"){box(g,6,7,43,43,shell);for(const r of [14,10,5])dot(g,27,28,r,{fill:r===5?"#748c98":"#e6edef"})}
  else if(id==="screen"||id==="nav-pc"||id==="eud"||id==="lan-client"){box(g,10,4,36,48,{...shell,rx:5});box(g,14,10,28,33,{fill:"#b7d9de"});strokePath(g,"M16 32 l8 -8 6 3 9 -9",{stroke:"#40848a"});dot(g,28,47,1.3)}
  else if(id==="dagr"||id==="gps-copy"||id==="plgr"||id==="rkdu"||id.startsWith("mc-")){box(g,10,6,36,46,shell);box(g,15,11,26,18,{fill:"#c9d6a5"});for(let i=0;i<6;i++)box(g,15+i%3*9,33+Math.floor(i/3)*8,6,4)}
  else if(id==="battery7"||id==="battery76"||id==="cwb"||id==="vehicle-dc"){box(g,11,12,34,38,shell);box(g,17,7,7,5);box(g,33,7,7,5);strokePath(g,"M18 22 h8 M22 18 v8 M33 22 h6");for(let i=0;i<3;i++)strokePath(g,"M16 "+(34+i*4)+" h23")}
  else if(id.startsWith("c-")||id==="c-tether"){strokePath(g,"M6 17 Q42 6 24 33 T48 44",{stroke:"#315969","stroke-width":3});box(g,2,10,10,13,shell);box(g,44,38,10,13,shell)}
  else if(id==="dtcs"||id==="kiv-335a"){box(g,12,10,34,39,shell);box(g,17,15,24,22,{fill:"#aabbb5"});box(g,18,5,8,6);for(let i=0;i<3;i++)strokePath(g,"M19 "+(20+i*4)+" h18");dot(g,36,43,2,{fill:"#357c65"})}
  else if(id==="rtwo"||id==="peer163"){strokePath(g,"M16 17 V2");box(g,12,15,31,37,shell);box(g,16,20,23,11,{fill:"#c9d6a5"});for(let i=0;i<3;i++)strokePath(g,"M17 "+(37+i*4)+" h18")}
  else if(id==="drawnCharger"||id==="cradle"||id==="vehicle-kit"){strokePath(g,"M5 22 V46 H50 V22 L43 28 V36 H13 V28 Z",{fill:"#d2dfe2"});box(g,19,12,17,22,shell);dot(g,42,41,2,{fill:"#4d967c"})}
  else{box(g,7,12,42,34,shell);box(g,13,17,27,13,{fill:"#bbcdcf"});for(let i=0;i<4;i++)strokePath(g,"M14 "+(34+i*2.7)+" h20");dot(g,43,39,2,{fill:"#4b7f86"})}
}

