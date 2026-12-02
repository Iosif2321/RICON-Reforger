/* Select a documentation profile before the common graph and assembly editors start. */
function selectStation(D) {
  const F=D.fleet, select=document.getElementById("stationSelect");
  const url=new URL(location.href), id=url.searchParams.get("station")||"prc163";
  const option=(parent,key,name)=>{const el=new Option(name,key);parent.append(el)};
  option(select,"prc163","AN/PRC-163 Falcon IV · RAD-006");
  for(const [shape,title] of Object.entries(F.groups)){
    const group=document.createElement("optgroup");group.label=title;
    for(const [key,station] of Object.entries(F.stations)){
      if(station.shape===shape)option(group,key,station.name+(station.rad.length?" · "+station.rad.join(" / "):""));
    }
    if(group.children.length)select.append(group);
  }
  select.value=Object.hasOwn(F.stations,id)?id:"prc163";
  select.onchange=()=>{const next=new URL(location.href);if(select.value==="prc163")next.searchParams.delete("station");else next.searchParams.set("station",select.value);next.hash="radio";location.assign(next.href)};
  if(select.value==="prc163")return;
  buildStationModel(D,id);
  const station=D.station,display=station.name;
  document.title=display+" · Схема оборудования RICON";document.querySelector(".identity h1").textContent=display;document.querySelector(".identity small").textContent=station.rad.join(" / ")||F.groups[station.shape];
  document.getElementById("assemblyOriginal").hidden=true;document.getElementById("assemblyService").hidden=true;
  document.getElementById("assemblyExample").textContent="Пример комплектации";
  document.getElementById("assemblyReset").textContent="Исходный комплект";
  document.getElementById("assemblyExport").title="Сохранить чертёж "+display;
  const rootLink=document.getElementById("stationPassport");rootLink.hidden=false;rootLink.href="#node/radio";
  buildStationPoster(D);
}

function buildStationModel(D,id) {
  const F=D.fleet;
  const station=F.stations[id],display=station.name;
  D.station={...station,id};
  const known={...D.nodes},catalog=D.portCatalog;
  const originalLevels=new Map(D.edges.map(e=>[e.u+"|"+e.v,e.k]));
  const graph={},edges=[],parents={radio:null},uniqueEdges=new Set(),visited=new Set();
  const evidenceLabels={listed:"Класс по источнику",doc:"По ведомости",design:"Проектная оснастка",kit:"Состав комплекта",port:"Позиция станции",game:"Конфигурация RICON",limit:"Требует уточнения"};
  function make(key,name,model,purpose,category,fields={},sources=[],file=null){
    return {id:key,name,short:name,model,previousName:model,desc:purpose,purpose,category,fields,sources,file,passport:false};
  }
  const stationRoot=make("radio",display,station.rad.join(" / "),station.note,F.groups[station.shape],
    {"Исполнение":F.groups[station.shape],...station.facts,"Из проектной документации":station.records.join(" "),"Предел проверки":"Корпус показан условно. Именованные изделия имеют отдельное основание. Позиции с меткой «Проект» описывают игровой комплект данной станции."},station.sources);
  graph.radio=stationRoot;
  const all={...known};
  for(const [key,part] of Object.entries(F.components))all[key]=make(key,part.name,part.model,part.desc,"Принадлежность",{},part.sources);
  function partId(raw){
    if(!raw.startsWith("~"))return raw;
    const role=raw.slice(1),key="fit-"+id+"-"+role;
    if(!all[key])all[key]=make(key,F.generic[role],display+" · игровой профиль","Представление принадлежности в схеме "+display+". Артикул конкретного изделия уточняется отдельно.","Оснастка данной модели",
      {"Совместимость":"Позиция ограничена данной станцией. Перенос в другую модель требует отдельной записи о совместимости."},station.sources.slice(0,2));
    return key;
  }
  function evidence(raw,refs){return refs.includes("game")?"game":!refs.length?"design":raw.startsWith("~")?"listed":"doc"}
  const componentEvidence={};
  function port(owner,slotKey,label,typeId,raws,refs){
    const choices=raws.map(partId),documented=refs.length&&!refs.includes("gap");
    const help=refs.includes("gap")?"Для конкретного исполнения не найдена ведомость подключаемых изделий.":
      documented?"Состав и роли приведены по источникам паспорта. Условные изделия отмечены в списке.":"Проектная позиция RICON. Артикул, разъём и аппаратная совместимость прототипа требуют сверки.";
    let iface=catalog.interfaces[typeId];
    if(!iface)iface=catalog.interfaces[typeId]={label,connector:label,connectorFamily:"specific",accepts:choices,note:help};
    const only=choices.filter(k=>iface.accepts.includes(k));
    if(only.length!==choices.length)throw Error("Несовместимый тип "+owner+" / "+typeId);
    for(const raw of raws)componentEvidence[owner+"."+slotKey+"."+partId(raw)]=evidence(raw,refs);
    return {key:slotKey,label,type:typeId,only,atlasProof:documented?"Ведомость":"Проект",help};
  }
  const built=new Set();
  function installChildPorts(raw){
    const key=partId(raw);if(built.has(key))return;built.add(key);
    const child=F.genericChildren[raw.slice(1)];
    let entries=raw.startsWith("~")&&child?[["extension",child[0],["~"+child[1]],""]]:(F.childSlots[raw]||[]);
    if(raw==="vaa"&&station.slots.includes("va148"))entries=[["TRAY","Монтажная рама",["mt6352"],"vaa"]];
    if(!entries.length)return;
    const slots=entries.map(([sk,label,options,ref])=>{
      const ix=(options.some(x=>x.startsWith("~"))?"fit."+id+".":"family.")+key+"."+sk;
      const result=port(key,sk,label,ix,options,ref?[ref]:[]);
      options.forEach(installChildPorts);return result;
    });
    catalog.devices[key]={slots};
  }
  // Restrict the factory radio's slots to the evidenced subset on another model.
  const baseline=catalog.devices.radio.slots;
  catalog.devices.peer163={slots:baseline.filter(s=>!["DATA","KIT"].includes(s.key))};
  const bindings=station.slots.map(t=>{
    const f=F.interfaces[t],oldType={power152:"radio.power",mission167:"radio.mission"}[t];
    const scoped=(t!=="ant68"&&f.accepts.some(k=>k.startsWith("~")))||!f.refs.length||f.refs.includes("gap");
    const idx=oldType||(scoped?"fit."+id+".":"family.")+t;
    const s=port("radio",t,f.label,idx,f.accepts,f.refs);
    f.accepts.forEach(installChildPorts);return s;
  });
  catalog.devices.radio={slots:bindings};
  function addEdge(u,v,label,k,note=""){
    const key=u+"|"+v;if(uniqueEdges.has(key))return;uniqueEdges.add(key);
    edges.push({u,v,label,k,note,slot:""});
  }
  function childNode(k){
    if(!graph[k]){
      if(!all[k])throw Error("Неизвестный модуль "+k);
      graph[k]=all[k];
    }
    return graph[k];
  }
  function descend(key){
    if(visited.has(key))return;visited.add(key);
    const config=catalog.devices[key];if(!config)return;
    const specs=config.slots||[];
    for(const s of specs){
      const ix=catalog.interfaces[s.type];if(!ix)throw Error(s.type);
      for(const v of (s.only||ix.accepts)){
        childNode(v);addEdge(key,v,s.label,componentEvidence[key+"."+s.key+"."+v]||originalLevels.get(key+"|"+v)||"design");descend(v);
      }
    }
  }
  D.branchIds=station.slots.map(t=>"slot-"+t);
  station.slots.forEach((t,index)=>{
    const branch=D.branchIds[index];
    const f=F.interfaces[t],s=bindings[index],refs=f.refs.map(k=>F.sources[k]).filter(Boolean);
    graph[branch]=make(branch,s.label,s.type,s.help,"Позиция "+display,{"Тип оснастки":f.kind,"Индекс профиля":s.type},refs.length?refs:station.sources);
    addEdge("radio",branch,s.label,"port");
    for(const raw of f.accepts){
      const v=partId(raw);childNode(v);
      const proof=evidence(raw,f.refs);const links=refs.filter(pair=>!graph[v].sources.some(x=>x[1]===pair[1]));
      if(links.length)graph[v]={...graph[v],sources:[...graph[v].sources,...links]};
      addEdge(branch,v,proof==="design"?"Игровая принадлежность":s.label,proof);descend(v);
    }
  });
  const queue=["radio"];for(let i=0;i<queue.length;i++)for(const e of edges)if(e.u===queue[i]&&!Object.hasOwn(parents,e.v)){parents[e.v]=e.u;queue.push(e.v)}
  D.nodes=graph;D.edges=edges;D.options={};D.parent=parents;D.library={...all,...graph};D.labels={...D.labels,...evidenceLabels};
  D.assemblyPorts=station.slots.slice();D.familyEvidence=componentEvidence;
}

if(typeof module!=="undefined"&&module.exports)module.exports={buildStationModel};

function buildStationPoster(D){
  const ns="http://www.w3.org/2000/svg";
  function mark(parent,tag,attrs,text){
    const el=document.createElementNS(ns,tag);for(const [k,v] of Object.entries(attrs))el.setAttribute(k,v);
    if(text!==undefined)el.textContent=text;parent.append(el);return el;
  }
  const stations=D.branchIds,margin=18,pw=372, gap=14;
  const cols=stations.length<3?1:2,heights=Array(cols).fill(100);
  const old=document.getElementById("scroll").querySelector("svg"),svg=document.createElementNS(ns,"svg");old.replaceWith(svg);
  svg.setAttribute("xmlns",ns);svg.setAttribute("width",cols*(pw+gap)+margin*2-gap);svg.setAttribute("role","img");
  svg.setAttribute("aria-label","Полная схема оборудования "+D.station.name);
  const header=mark(svg,"rect",{width:"100%",height:78,fill:"#153243"});
  mark(svg,"text",{x:18,y:32,fill:"#fff","font-size":19,"font-weight":680},D.station.name);
  mark(svg,"text",{x:18,y:58,fill:"#badedb","font-size":12},"RICON   /   "+D.fleet.groups[D.station.shape]+"   /   "+D.edges.length+" связей");
  for(const t of stations){
    const col=heights.indexOf(Math.min(...heights)),x=margin+col*(pw+gap),y=heights[col];
    const g=mark(svg,"g",{id:"branch-"+t});const bg=mark(g,"rect",{x,y,width:pw,height:46,rx:5,fill:"#fff",stroke:"#b7c9cd"});
    const getLink=(node,via)=>{const a=mark(g,"a",{"data-node":node,"data-via":via,href:"equipment-map.html?station="+D.station.id+"#node/"+node});mark(a,"title",{},D.nodes[node].name);return a};
    mark(getLink(t,"radio"),"text",{x:x+12,y:y+27,"font-size":15,"font-weight":650,fill:"#124b52"},D.nodes[t].name);
    let at=y+45;
    function children(k,depth){
      for(const e of D.edges.filter(e=>e.u===k)){
        const n=D.nodes[e.v],lx=x+10+depth*12,a=getLink(e.v,e.u);
        mark(a,"rect",{x:lx,y:at,width:pw-(lx-x)-8,height:40,rx:3,fill:"#f1f6f7"});
        const title=(D.parent[e.v]===e.u?"":"↗ ")+n.name;
        mark(a,"text",{x:lx+7,y:at+16,"font-size":12,fill:"#193746"},title.length>41?title.slice(0,40)+"…":title);
        const info=D.labels[e.k]+(n.model?" · "+n.model:"");
        mark(a,"text",{x:lx+7,y:at+32,"font-size":10,fill:e.k==="design"?"#80518d":"#397574"},info.length>48?info.slice(0,47)+"…":info);
        at+=43;if(D.parent[e.v]===e.u)children(e.v,depth+1);
      }
    }children(t,0);
    if(at===y+45){mark(g,"text",{x:x+12,y:at+14,"font-size":12,fill:"#6e6372"},"Совместимые изделия уточняются");at+=30}
    bg.setAttribute("height",at-y+6);heights[col]=at+22;
  }
  svg.setAttribute("height",Math.max(...heights));svg.setAttribute("viewBox","0 0 "+svg.getAttribute("width")+" "+svg.getAttribute("height"));svg.setAttribute("font-family","Segoe UI,Arial,sans-serif");
}

