const W=200,GAP=74,ROW=24,margin=32;
const wideChassis=D.station&&["vehicle","air","rack","relay","dock","rx","desktop","packdial","packdigital","case"].includes(D.station.shape);
const RW=D.station?(wideChassis?255:157):195,RH=D.station?(wideChassis?190:245):357;
const familySides=[rootOrder.filter((_,i)=>i%2===0),rootOrder.filter((_,i)=>i%2===1)];
const anchors={RF1:[43,-1],RF2:[165,-1],ADF:[195,70],DATA:[195,208],MSN:[0,59],PWR:[157,357]};
if(D.station){
  const palette={RF:"#96622b",AUDIO:"#176b87",DATA:"#096f72",CTRL:"#496090",MOD:"#805699",PWR:"#a04738",KIT:"#726644"};
  for(const [side,ids] of familySides.entries())ids.forEach((key,i)=>{
    anchors[key]=[side?RW:0,Math.round((i+1)*RH/(ids.length+1))];tones[key]=palette[D.fleet.interfaces[key].kind];
  });
}
function measure(path,n){
  const socketsHere=n?portsFor(n.id,path):[];
  const h=n?100+socketsHere.length*ROW:70;
  const kids=socketsHere.filter(s=>n.children[s.key]).map(s=>measure(path+"."+s.key,n.children[s.key]));
  const total=kids.reduce((v,k)=>v+k.span,0)+Math.max(0,kids.length-1)*18;
  return {path,n,h,kids,span:Math.max(h,total),sockets:socketsHere};
}
function positions(branch,side,depth,top){
  const x=side<0?-depth*(W+GAP):RW+GAP+(depth-1)*(W+GAP);
  const y=top+(branch.span-branch.h)/2;
  Object.assign(branch,{x,y,side});layout[branch.path]=branch;
  for(const [i,s] of branch.sockets.entries())portMarks[branch.path+"."+s.key]={x:side<0?x:x+W,y:y+104+i*ROW};
  const sum=branch.kids.reduce((v,k)=>v+k.span,0)+Math.max(0,branch.kids.length-1)*18;
  let kidY=top+(branch.span-sum)/2;
  for(const kid of branch.kids){positions(kid,side,depth+1,kidY);kidY+=kid.span+18}
}
function diagramLayout(){
  layout={};portMarks={};
  for(const [side,ids] of (D.station?[[-1,familySides[0]],[1,familySides[1]]]:[[-1,root.children.KIT||split(selected)[0]==="KIT"?["RF1","MSN","PWR","KIT"]:["RF1","MSN","PWR"]],[1,["RF2","ADF","DATA"]]])){
    const stack=ids.map(k=>measure(k,root.children[k]));
    const spacing=33,height=stack.reduce((v,k)=>v+k.span,0)+Math.max(0,stack.length-1)*spacing;
    let top=(RH-height)/2;
    for(const branch of stack){positions(branch,side,1,top);top+=branch.span+spacing}
  }
  const boxes=Object.values(layout);
  const left=Math.min(0,...boxes.map(b=>b.x))-margin,right=Math.max(RW,...boxes.map(b=>b.x+W))+margin;
  const top=Math.min(-66,...boxes.map(b=>b.y))-margin,bottom=Math.max(RH+40,...boxes.map(b=>b.y+b.h))+margin;
  bounds={x:left,y:top,w:right-left,h:bottom-top};
}
function drawWire(g,b){
  const key=split(b.path)[0],tone=tones[key],target=[b.side<0?b.x+W:b.x,b.y+34];
  if(!b.n||b.path==="KIT")return;
  const multi=b.path.includes("."),mark=multi?portMarks[b.path]:null;
  const from=mark?[mark.x,mark.y]:anchors[key];let d="M"+from[0]+" "+from[1];
  if(!multi&&(key==="RF1"||key==="RF2"||key==="PWR")){
    const ry=key==="PWR"?RH+15:-17;
    d+=" V"+ry+" H"+(target[0]-b.side*(GAP/2))+" V"+target[1]+" H"+target[0];
  }else{
    const lane=(target[0]+from[0])/2;
    d+=" H"+lane+" V"+target[1]+" H"+target[0];
  }
  const mounting=D.station&&D.fleet.interfaces[key]?.kind==="KIT";
  strokePath(g,d,{stroke:tone,"stroke-width":b.path===selected?2.8:1.55,"stroke-dasharray":mounting?"4 3":"none"});
}
function radioBody(g){
  if(D.station){familyHousing(g);return}
  const source=document.querySelector("#assemblyOriginal #radioChassis");
  const clone=source.cloneNode(true);
  const msn=root.children.MSN?.id||null,power=root.children.PWR?.id||null;
  clone.querySelector("#scrStatus").textContent=power?(msn?"MSN · "+short(msn):"MSN · СЛОТ СВОБОДЕН"):"ПИТАНИЕ ОТКЛЮЧЕНО";
  clone.querySelector("#rt1AntState").textContent=root.children.RF1?"RF1: ПОДКЛ.":"RF1: СВОБОДЕН";
  clone.querySelector("#rt2AntState").textContent=root.children.RF2?"RF2: ПОДКЛ.":"RF2: СВОБОДЕН";
  clone.querySelector("#busLine2").textContent=power==="drawnCharger"?"Источник: выноска rev48":power?"Подключено: "+short(power):"Вход питания свободен";
  if(!power){for(const k of ["scrLineA","scrLineB"])clone.querySelector("#"+k).textContent="—"}
  clone.removeAttribute("id"); for(const child of clone.querySelectorAll("[id]"))child.removeAttribute("id");
  clone.setAttribute("transform","translate(-365 -185)");g.append(clone);
  label(g,RW/2,-47,"AN/PRC-163",23,{"text-anchor":"middle","font-weight":750});
  label(g,RW/2,-30,"FALCON IV  /  RAD-006",10,{"text-anchor":"middle","font-family":"Consolas,monospace","letter-spacing":"1.5"});
  for(const key of rootOrder){
    const [x,y]=anchors[key],tone=tones[key],active=selected===key;
    const port=element("g",{},g);action(port,key,"Изменить "+key);
    box(port,x-17,y-9,34,18,{fill:active?tone:"#fff",stroke:tone,"stroke-width":active?2.2:1.6});
    label(port,x,y+3.4,key,10,{"text-anchor":"middle",fill:active?"white":tone,"font-family":"Consolas,monospace","font-weight":700});
  }
}
function compactModel(id,max){const ref=model(id);return ref.length>max?ref.slice(0,max-1)+"…":ref}
function leafReason(id){return card(id).end||"На этой стороне сборки дальнейший совместимый прибор пока не подтверждён."}
function endLabel(id){return card(id).end?.startsWith("Оконеч")?"Конец ветви":"См. границу в паспорте"}
function drawComponent(g,b){
  const tone=tones[split(b.path)[0]],group=element("g",{transform:"translate("+b.x+" "+b.y+")","data-instance":b.path},g);
  const active=b.path===selected,port=lookup(b.path).s;
  box(group,0,0,W,b.h,{rx:7,stroke:active?tone:"#a7b9c1","stroke-width":active?2.8:1.25,fill:b.n?"#fff":"#f5f9fa","stroke-dasharray":b.n||active?"none":"4 3"});
  const face=element("g",{},group);action(face,b.path,(b.n?"Заменить ":"Подключить ")+(b.n?full(b.n.id):port.label));
  box(face,1,1,W-2,b.n?94:b.h-2,{rx:6,fill:"transparent",stroke:"none"});
  dot(group,b.side<0?W:0,34,3.8,{stroke:tone,fill:b.n?tone:"#fff","pointer-events":"none"});
  const key=split(b.path).at(-1);
  const activeLevel=D.station&&b.n?D.familyEvidence[lookup(b.path).owner.id+"."+key+"."+b.n.id]:null;
  const status=activeLevel?(activeLevel==="design"?"ПРОЕКТ":activeLevel==="listed"?"КЛАСС":activeLevel==="game"?"RICON":"ВЕДОМОСТЬ"):(b.n?"ПОДКЛЮЧЕНО":"СВОБОДНО");
  const caption=(b.path.includes(".")||D.station?port.label:key)+(b.path.includes(".")&&!activeLevel?"":" / "+status);
  const headLabel=label(face,10,16,caption,9,{fill:tone,"font-family":"Consolas,monospace","font-weight":700});
  if(headLabel.getComputedTextLength()>W-20){headLabel.setAttribute("textLength",W-20);headLabel.setAttribute("lengthAdjust","spacingAndGlyphs")}
  if(!b.n){
    dot(face,21,42,10,{stroke:tone});strokePath(face,"M16 42 h10 M21 37 v10",{stroke:tone});
    label(face,40,40,"Ничего не подключено",12,{"font-weight":620});
    label(face,40,56,"Подключить",11,{fill:tone});return;
  }
  const id=b.n.id,ico=element("g",{transform:"translate(9 19) scale(.92)","data-glyph":id},face);glyph(ico,id);
  const title=short(id),words=title.split(/\s+/),lines=[""];
  for(const word of words){const k=lines.length-1;if(lines[k]&&lines[k].length+word.length>16)lines.push(word);else lines[k]+=(lines[k]?" ":"")+word}
  const visible=lines.slice(0,3);
  if(lines.length>3)visible[2]+="…";
  for(const [i,line] of visible.entries()){
    const txt=label(face,66,lines.length>1?34+i*14:45,line,12,{"font-weight":700});
    if(txt.getComputedTextLength()>W-73){txt.setAttribute("textLength",W-73);txt.setAttribute("lengthAdjust","spacingAndGlyphs")}
  }
  if(model(id))label(face,12,77,compactModel(id,29),9.2,{fill:"#38576b","font-family":"Consolas,monospace"});
  const inlet=["g457","g458"].includes(id)?"P1 RADIO · к станции":id==="peer163"?"DATA · к хабу":id==="star-pan-vi"?"RADIO 1 · к адаптеру":b.sockets.length?"Гнёзда: "+Object.keys(b.n.children).length+" / "+b.sockets.length:endLabel(id);
  label(face,12,92,inlet,9.3,{fill:"#546c77"});
  for(const [i,s] of b.sockets.entries()){
    const y=104+i*ROW,path=b.path+"."+s.key,used=b.n.children[s.key],hot=selected===path;
    const sg=element("g",{},group);action(sg,path,"Выбрать "+s.label+" на "+short(id));
    box(sg,3,y-10,W-6,21,{rx:3,stroke:hot?tone:"none",fill:hot?"#e3f2f0":i%2?"#fff":"#f1f5f7"});
    dot(sg,b.side<0?4:W-4,y,3,{stroke:tone,fill:used?tone:"#fff"});
    label(sg,12,y+4,s.label,10.5,{"font-weight":550});
    label(sg,W-12,y+4,used?"●":s.devices.length?"+":"ⓘ",13,{"text-anchor":"end",fill:tone,"font-weight":700});
  }
}
function paint(){
  diagramLayout();paper.replaceChildren();paper.setAttribute("viewBox",[bounds.x,bounds.y,bounds.w,bounds.h].join(" "));
  const defs=element("defs",{},paper),grid=element("pattern",{id:"assembly-grid",width:20,height:20,patternUnits:"userSpaceOnUse"},defs);
  strokePath(grid,"M20 0 H0 V20",{stroke:"#dce7ed","stroke-width":.8});box(paper,bounds.x,bounds.y,bounds.w,bounds.h,{rx:0,stroke:"none",fill:"#fff"});
  box(paper,bounds.x,bounds.y,bounds.w,bounds.h,{rx:0,stroke:"none",fill:"url(#assembly-grid)"});
  const wires=element("g",{"aria-hidden":"true"},paper);for(const b of Object.values(layout))drawWire(wires,b);
  radioBody(element("g",{},paper));for(const b of Object.values(layout))drawComponent(paper,b);
  applyCamera();
}
function applyCamera(){
  if(!viewport.clientWidth)return;
  if(autoFit){
    const fit=Math.min(viewport.clientWidth/bounds.w,viewport.clientHeight/bounds.h,1.65);
    scale=fullFit ? fit : Math.max(window.innerWidth<=760 ? 0.68 : 0.82,fit);
  }
  paper.style.width=bounds.w*scale+"px";paper.style.height=bounds.h*scale+"px";$("assemblyScale").textContent=Math.round(scale*100)+" %";
}
function focusXY(x,y){
  viewport.scrollTo({left:Math.max(0,(x-bounds.x)*scale-viewport.clientWidth/2),top:Math.max(0,(y-bounds.y)*scale-viewport.clientHeight/2)});
}
function reveal(path){
  if(bounds.w*scale<=viewport.clientWidth+1&&bounds.h*scale<=viewport.clientHeight+1)return;
  const b=layout[path],p=portMarks[path];if(!b&&!p)return;
  const x=b?b.x+W/2:p.x,y=b?b.y+b.h/2:p.y;
  const dx=(x-bounds.x)*scale-viewport.scrollLeft,dy=(y-bounds.y)*scale-viewport.scrollTop;
  if(dx<35||dy<30||dx>viewport.clientWidth-35||dy>viewport.clientHeight-30)focusXY(x,y);
}
function zoomBy(amount){
  const cx=bounds.x+(viewport.scrollLeft+viewport.clientWidth/2)/scale,cy=bounds.y+(viewport.scrollTop+viewport.clientHeight/2)/scale;
  autoFit=false;scale=Math.max(.2,Math.min(2.5,scale*amount));applyCamera();focusXY(cx,cy);
}
function uiButton(text,fn,cls){return button(text,fn,cls)}
function illustration(id){const svg=element("svg",{viewBox:"0 0 58 61",width:41,height:42,"aria-hidden":"true"});glyph(svg,id);return svg}
function inspect(){
  const at=lookup(selected),panel=$("assemblyInspector");panel.replaceChildren();
  const topKey=split(selected)[0];panel.style.setProperty("--socket-color",tones[topKey]);
  const trail=item("div",undefined,"asmtrail");let path="";
  for(const k of split(selected)){
    path=path?path+"."+k:k;const target=path;
    if(trail.childNodes.length)trail.append(document.createTextNode(" › "));
    trail.append(uiButton(lookup(path).s.label.split(" · ")[0],()=>activate(target)));
  }
  panel.append(trail,item("h2",at.s.label));
  const installed=item("div",undefined,"asmInstalled");
  if(at.child){
    installed.append(illustration(at.child.id));const text=item("div");text.append(item("small","На чертеже"),item("b",full(at.child.id)),item("span",purpose(at.child.id),"partPurpose"));if(model(at.child.id))text.append(item("small",model(at.child.id),"partModel"));installed.append(text);
    installed.append(uiButton("Снять",()=>replace(selected,null),"asmRemove"));
  }else{installed.append(item("span","○","asmVacant"),item("b","Свободный разъём"))}
  panel.append(installed);
  if(D.station){
    const proof=at.child?D.familyEvidence[at.owner.id+"."+at.s.key+"."+at.child.id]:null;
    panel.append(item("p",proof?D.labels[proof]:(at.s.atlasProof||"Карта совместимых компонентов"),"stationEvidence"));
  }
  if(at.s.help)panel.append(item("p",at.s.help,"asmHint"));
  const typeInfo=item("details",undefined,"interfaceInfo");
  typeInfo.append(item("summary","Тип подключения · "+catalog.interfaces[at.s.type].connector));
  typeInfo.append(item("p","Индекс совместимости RICON: "+at.s.type));
  const others=Object.keys(ports).filter(k=>k!==at.owner.id&&ports[k].some(p=>p.type===at.s.type)).map(full);
  if(others.length)typeInfo.append(item("p","Та же группа в каталоге: "+[...new Set(others)].join(", ")+"."));
  const family=catalog.connectorFamilies[catalog.interfaces[at.s.type].connectorFamily];
  typeInfo.append(item("p",family.label+" · "+family.note),link("Правила и каталог индексов","equipment-interfaces.md"));
  panel.append(typeInfo);
  if(at.child){
    const pp=portsFor(at.child.id,selected,at.owner.id);
    if(pp.length){
      panel.append(item("h3","Разъёмы устройства"));const children=item("div",undefined,"asmPorts");
      for(const s of pp){const nested=selected+"."+s.key,child=at.child.children[s.key];const b=uiButton("",()=>activate(nested));b.dataset.chooseSlot=nested;b.append(item("b",s.label),item("small",child?short(child.id):s.devices.length?"+ Подключить":"Сведения о разъёме"));children.append(b)}
      panel.append(children);
    }
    const shared=D.fleet.shared[at.child.id];
    if(shared){
      const aside=item("div",undefined,"sharedFit");aside.append(item("b","Также в схемах: "));
      for(const sid of shared){
        if(sid===(D.station?.id||"prc163"))continue;
        const href=new URL(location.href);if(sid==="prc163")href.searchParams.delete("station");else href.searchParams.set("station",sid);href.hash="radio";
        const other=link(sid==="prc163"?"AN/PRC-163":D.fleet.stations[sid].name,href.href);
        other.title=D.fleet.paths[at.child.id][sid].join(" → ");aside.append(other);
      }
      panel.append(aside);
    }
    if(!pp.length)panel.append(item("p",leafReason(at.child.id),"asmHint"));
    const passport=uiButton("Паспорт и справочные связи ↗",()=>openDevice(card(at.child.id).id),"asmLink");panel.append(passport);
  }
  if(at.s.devices.length)panel.append(item("h3",at.child?"Заменить устройство":"Выберите оборудование"));
  else panel.append(uiButton("Паспорт родительского прибора ↗",()=>openDevice(card(at.owner.id).id),"asmLink"));
  const choices=item("div",undefined,"asmChoices");
  const emptyChoice=uiButton("",()=>replace(selected,null),"asmEmptyChoice");
  emptyChoice.setAttribute("aria-label","Ничего не подключено");
  emptyChoice.setAttribute("aria-pressed",String(!at.child));
  const emptyIcon=item("span","○","asmVacant");emptyIcon.setAttribute("aria-hidden","true");
  const emptyText=item("span");
  emptyText.append(item("b","Ничего не подключено"),item("span",at.child?"Освободить это место вместе с его дочерней ветвью.":"Это место свободно.","partPurpose"));
  emptyChoice.append(emptyIcon,emptyText);
  if(!at.child)emptyChoice.append(item("small","✓"));
  choices.append(emptyChoice);
  for(const id of at.s.devices){const b=uiButton("",()=>replace(selected,id));b.dataset.install=id;b.setAttribute("aria-pressed",String(at.child?.id===id));
    const desc=item("span");desc.append(item("b",full(id)),item("span",purpose(id),"partPurpose"));if(model(id))desc.append(item("small",model(id),"partModel"));
    if(D.station){const level=D.familyEvidence[at.owner.id+"."+at.s.key+"."+id];if(level)desc.append(item("small",D.labels[level],"partModel"))}
    b.append(illustration(id),desc);if(at.child?.id===id)b.append(item("small","✓"));
    choices.append(b);
  }panel.append(choices);
  const rootPort=D.station&&rootOrder.includes(selected)?"slot-"+selected:P.includes(selected)?selected:null;if(rootPort)panel.append(uiButton("Все связи "+(D.station?at.s.label:rootPort)+" ↗",()=>openDevice(rootPort),"asmLink"));
}
function render(changed){
  if(!lookup(selected))selected=firstSlot;
  inspect();paint();
  $("assemblyUndo").disabled=!history.length;
  $("assemblyBare").disabled=Object.keys(root.children).length===0;
  $("assemblyReset").disabled=JSON.stringify(root)===JSON.stringify(initial());
  $("assemblyCount").textContent=tally(root)+" устройств и принадлежностей";
  for(const b of $("assemblyPorts").querySelectorAll("button"))b.setAttribute("aria-pressed",String(b.dataset.root===split(selected)[0]));
  if(changed)reveal(selected);
}
for(const key of rootOrder){const b=uiButton(D.station?ports.radio.find(s=>s.key===key).label:key,()=>activate(key));b.dataset.root=key;$("assemblyPorts").append(b)}
$("assemblyService").onclick=()=>activate("KIT");
function paperAction(e){const g=e.target.closest("[data-assembly-slot]");if(!g)return;const path=g.dataset.assemblySlot;activate(path,false);
  if(e.type==="keydown")requestAnimationFrame(()=>paper.querySelector('[data-assembly-slot="'+path+'"]')?.focus());}
paper.addEventListener("click",paperAction);paper.addEventListener("keydown",e=>{if(e.key==="Enter"||e.key===" "){e.preventDefault();paperAction(e)}});
$("assemblyPlus").onclick=()=>zoomBy(1.25);$("assemblyMinus").onclick=()=>zoomBy(.8);
$("assemblyFit").onclick=()=>{autoFit=true;fullFit=true;applyCamera();viewport.scrollTo(0,0)};
$("assemblyFocus").onclick=()=>{autoFit=false;scale=1.1;applyCamera();const b=layout[selected],p=portMarks[selected];if(b)focusXY(b.x+W/2,b.y+b.h/2);else if(p)focusXY(p.x,p.y)};
$("assemblyUndo").onclick=()=>{const last=history.pop();if(!last)return;root=JSON.parse(last.root);selected=last.selected;save();render(true);$("assemblyFeedback").textContent="Последняя замена отменена."};
$("assemblyBare").onclick=()=>{
  if(!Object.keys(root.children).length)return;
  remember();
  root=instance("radio");
  selected=firstSlot;autoFit=true;fullFit=true;
  save();render(true);
  $("assemblyFeedback").textContent="Рация без навесного оборудования. Все разъёмы и позиция принадлежностей свободны.";
  if(window.innerWidth<=760)viewport.scrollIntoView({block:"start"});
};
$("assemblyExample").onclick=()=>{
  remember();
  if(D.station){
    root=instance("radio");
    for(const s of ports.radio){
      const ids=s.devices;if(ids.length){const preferred=ids.find(k=>!k.startsWith("fit-"))||ids[0];root.children[s.key]=instance(preferred)}
    }
    selected=firstSlot;autoFit=true;fullFit=true;save();render(true);
    $("assemblyFeedback").textContent="Пример сборки. Откройте позицию, чтобы увидеть основание совместимости.";
    return;
  }
  const headphones=instance("headset-02"),adapter=instance("g457"),hub=instance("star-pan-vi");
  headphones.children.eud=instance("eud");
  adapter.children.hub=hub;hub.children.pan1=instance("dagr");
  root.children.ADF=headphones;root.children.DATA=adapter;
  selected="DATA.hub";autoFit=true;fullFit=true;save();render(true);
  $("assemblyFeedback").textContent="На ADF установлена гарнитура с терминалом, на DATA — адаптер с хабом и навигатором.";
  if(window.innerWidth<=760)viewport.scrollIntoView({block:"start"});
};
$("assemblyReset").onclick=()=>{remember();root=initial();selected=firstSlot;autoFit=true;fullFit=false;save();render(true);$("assemblyFeedback").textContent=D.station?"Восстановлена исходная пустая схема.":"Восстановлен исходный комплект rev48."};
$("assemblyExport").onclick=()=>{const copy=paper.cloneNode(true);copy.removeAttribute("style");copy.setAttribute("width",String(bounds.w));copy.setAttribute("height",String(bounds.h));
  const title=element("title",{},null);title.textContent="RICON · "+(D.station?.name||"AN/PRC-163")+" · Текущая сборка";copy.prepend(title);
  const url=URL.createObjectURL(new Blob([new XMLSerializer().serializeToString(copy)],{type:"image/svg+xml;charset=utf-8"}));
  const a=link("",url);a.download=(D.station?.id||"AN-PRC-163")+"-assembly.svg";a.click();setTimeout(()=>URL.revokeObjectURL(url),1200)};
new ResizeObserver(applyCamera).observe(viewport);
window.addEventListener("hashchange",()=>{if(!page.hidden)requestAnimationFrame(applyCamera)});
render(false);
if(window.innerWidth<=760)focusXY(RW/2,RH/2);
})();

