/* Use the same pictograms for the same accessory on different carriers. */
function familyGlyph(id){
  const role=id.startsWith("fit-"+D.station.id+"-")?id.slice(D.station.id.length+5):id;
  const shapes={
    "ant-long":"longwire whip whip2 mobileant at271 oe505 bnc-ant","ant-blade":"at892","ant-remote":"remote a68 ab591",
    "c-usb":"cable ethernet usb160 feed","h250":"handset h189 us-h250 codan250 codan2320 handcontrol",
    "headset-01":"headset phones","headset-x5":"mpu-ear","lapel":"ptt prr-single prr-dual mpu-ptt mic hm243 hm165 hm228 hm152t hm219 hm220 hm221 hm222 hm222h sm16 hm168 hm158 hm152 lapel162",
    "battery7":"battery supply power dc ba5588 ba4386 bb451 bp260 bb2590 ba5590 bp13 bp26 tw1450 bp306 bp279 bp287 bp293 bp300 bp272 mbatt",
    "cradle":"bracket mount stand rack box160 cy2562 box162 bc251 bc213 bc223 bc241 tw1460 chg162 mb-chg vaa cva113 mt6352",
    "ant-bag":"frame straps strap pouch clip bag case carry storage insert cw503 cy3700 cover",
    "eud":"terminal desk screen console codan2330","rkdu":"panel codan2340 kdu160 arc12561 arc12719 o2 mk2",
    "rtwo":"portable unit sinrt mbitr-unit jem-unit","speaker":"sp41 sm26","star-pan-vi":"rk-wifi rk-fiber rk-ethernet rk-optical rk-satellite hri200"};
  for(const [shape,roles] of Object.entries(shapes))if(roles.split(" ").includes(role))return shape;
  return id;
}

/* Schematic housings for the non-reference stations. Positions are schematic, not mechanical drawings. */
function familyHousing(g){
  const s=D.station,kind=s.shape,w=RW,h=RH;
  const wide=["vehicle","air","rack","dock","desktop","relay","rx"].includes(kind);
  const rescue=["marine","satphone","rescue"].includes(kind);
  const noScreen=["knob","personal","packdial","case"].includes(kind);
  const rack=["rack","relay","air","dock"].includes(kind);
  const metal={fill:rack?"#dce4e8":rescue?"#f3e5b6":"#dce5dc",stroke:"#364c57","stroke-width":2};
  function dial(x,y,r){dot(g,x,y,r,{fill:"#e5ebeb",stroke:"#42606b","stroke-width":2});for(let i=0;i<8;i++){const a=i*Math.PI/4;strokePath(g,"M"+(x+Math.cos(a)*(r-3))+" "+(y+Math.sin(a)*(r-3))+" l"+(2*Math.cos(a))+" "+(2*Math.sin(a)),{stroke:"#6f858e"})}strokePath(g,"M"+x+" "+y+" l"+(r*.45)+" "+(-r*.64))}
  const modelText=s.name.length>42?s.name.slice(0,39)+"…":s.name;
  label(g,w/2,-32,modelText,modelText.length>24?13:19,{"text-anchor":"middle","font-weight":720});
  label(g,w/2,-15,D.fleet.groups[kind],11,{"text-anchor":"middle",fill:"#486977"});
  if(!wide&&kind!=="mesh"){box(g,24,-10,12,17,{fill:"#667b7c"});box(g,w-48,-7,14,13,{fill:"#667b7c"})}
  box(g,0,0,w,h,{...metal,rx:rescue?18:rack?4:9});box(g,8,7,w-16,h-14,{rx:5,fill:"#f2f5ef",stroke:"#a0afb0"});
  for(const x of [13,w-13])for(const y of [14,h-14])dot(g,x,y,2.4,{fill:"#74868c",stroke:"none"});
  if(rack){for(const x of [17,w-25]){box(g,x,32,8,h-65,{fill:"#b1bfc0",rx:3});dot(g,x+4,38,1.3);dot(g,x+4,h-39,1.3)}}
  const ax=wide?36:20,aw=w-2*ax;
  if(kind==="dock"){
    box(g,ax,25,aw,h-54,{fill:"#c3cdce"});const two=s.slots.includes("dock148b"),pw=(aw-18)/(two?2:1);
    for(let i=0;i<(two?2:1);i++){box(g,ax+6+i*(pw+4),31,pw,h-69,{fill:"#526871"});box(g,ax+12+i*(pw+4),40,pw-12,h-96,{fill:"#dfe6e2"});label(g,ax+pw/2+i*(pw+4),h-51,String(i+1),11)}
  }else if(kind==="mesh"||kind==="relay"||kind==="rack"){
    for(let i=0;i<6;i++)strokePath(g,"M"+ax+" "+(27+i*6)+" h"+Math.floor(aw*.47),{stroke:"#718487","stroke-width":2});
    box(g,ax+aw*.54,25,aw*.45,39,{fill:"#b5c6c6"});
    label(g,ax+aw*.76,49,kind==="mesh"?"DATA":"RICON",12,{"text-anchor":"middle"});
    for(let i=0;i<3;i++){box(g,ax+i*(aw/3),h-57,aw/3-6,29,{fill:"#e2e8e4"});dot(g,ax+12+i*(aw/3),h-44,3,{fill:"#557570"})}
  }else{
    if(noScreen){
      dial(ax+19,40,13);dial(w-ax-19,40,13);
      if(kind==="packdial") {box(g,ax+41,25,aw-80,24,{fill:"#e8e2c7"});for(let i=0;i<5;i++)strokePath(g,"M"+(ax+45+i*9)+" 30 v7")}
      for(let i=0;i<4;i++)strokePath(g,"M"+(ax+6)+" "+(85+i*7)+" h"+(aw-12),{stroke:"#758882","stroke-width":2});
    }else{
      const displayY=wide?28:37;
      box(g,ax,displayY,aw-(wide?54:0),wide?43:53,{fill:rescue?"#cedfe2":"#d4dfcb",rx:3});
      label(g,ax+8,displayY+24,kind==="rx"||kind==="rxhand"?"ПРИЁМ":kind==="air"?"БОРТОВОЙ БЛОК":"СВЯЗЬ",11,{"font-family":"Consolas,monospace",fill:"#385354"});
      if(wide)dial(w-ax-19,displayY+22,16);
      if(!wide)for(let i=0;i<6;i++)box(g,ax+(i%3)*(aw/3),104+Math.floor(i/3)*17,aw/3-5,11,{rx:2,fill:"#b7c6c4"});
      else for(let i=0;i<4;i++)box(g,ax+i*(aw/4),84,aw/4-8,11,{rx:2,fill:"#c2cecc"});
    }
    if(!wide){box(g,ax,h-67,aw,43,{fill:"#c7d2c8"});for(let i=0;i<3;i++)strokePath(g,"M"+(ax+9)+" "+(h-57+i*7)+" h"+(aw-18),{stroke:"#899c92"})}
  }
  label(g,w/2,h-12,"RICON · УСЛОВНЫЙ ВИД",8,{"text-anchor":"middle",fill:"#435961","letter-spacing":1});
  for(const key of rootOrder){
    const [x,y]=anchors[key],tone=tones[key],p=element("g",{},g),active=selected===key;
    action(p,key,"Изменить "+ports.radio.find(r=>r.key===key).label);
    box(p,x-16,y-8,32,16,{fill:active?tone:"#fff",stroke:tone});
    label(p,x,y+3,"P"+(rootOrder.indexOf(key)+1),9,{"text-anchor":"middle",fill:active?"white":tone,"font-weight":650});
  }
}

