/* Export the browser's own diagram and complete tree so the offline sheets match the editor. */
"use strict";
const fs=require("node:fs"),path=require("node:path"),{pathToFileURL}=require("node:url");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"../.."),base=path.join(root,"docs/plan/agy-comms");
const dir=path.join(base,"radio-atlas/sheets"),entry=path.join(base,"prc163-modules/equipment-map.html");
fs.mkdirSync(dir,{recursive:true});
let pw;
try{pw=require("playwright")}catch(e){if(!process.env.PLAYWRIGHT_MODULE)throw e;pw=require(process.env.PLAYWRIGHT_MODULE)}
(async()=>{
  const browser=await pw.chromium.launch({headless:true,executablePath:process.env.PLAYWRIGHT_BROWSER||undefined,args:["--disable-background-networking","--disable-extensions"]});
  try{
    const context=await browser.newContext({offline:true,viewport:{width:1480,height:960}}),page=await context.newPage();
    const errors=[],network=[];page.setDefaultTimeout(4500);page.on("pageerror",e=>errors.push(String(e)));
    page.on("request",r=>{if(/^https?:/.test(r.url()))network.push(r.url())});
    await page.goto(pathToFileURL(entry).href);const keys=await page.locator("#stationSelect option").evaluateAll(ns=>ns.map(n=>n.value));
    const receipts=[];
    for(const id of keys){
      if(id==="prc163")continue;
      if(!/^[a-z0-9-]+$/.test(id))throw Error("Invalid station id");
      const url=pathToFileURL(entry);url.searchParams.set("station",id);await page.goto(url.href);await page.locator("#assemblyInspector h2").waitFor();
      const result=await page.evaluate(()=>{
        document.querySelector("#assemblyExample").click();
        const ns="http://www.w3.org/2000/svg",paper=document.querySelector("#assemblyPaper").cloneNode(true),tree=document.querySelector("#scroll svg").cloneNode(true);
        const width=Math.max(860,Number(tree.getAttribute("width"))),vb=paper.getAttribute("viewBox").split(/\s+/).map(Number);
        const scale=Math.min(1.1,(width-24)/vb[2],560/vb[3]);const sheetH=Math.ceil(vb[3]*scale)+16,start=80+sheetH;
        const outer=document.createElementNS(ns,"svg");outer.setAttribute("width",width);outer.setAttribute("height",start+Number(tree.getAttribute("height")));
        outer.setAttribute("viewBox","0 0 "+width+" "+outer.getAttribute("height"));outer.setAttribute("font-family","Segoe UI,Arial,sans-serif");
        const add=(tag,attrs,text)=>{const e=document.createElementNS(ns,tag);for(const [k,v] of Object.entries(attrs))e.setAttribute(k,v);if(text)e.textContent=text;outer.append(e);return e};
        add("title",{},D.station.name+" · схема станции и полное дерево RICON");add("rect",{width:"100%",height:"100%",fill:"#fff"});
        add("text",{x:16,y:29,"font-size":22,"font-weight":680,fill:"#183746"},D.station.name);
        add("text",{x:16,y:54,"font-size":13,fill:"#47606b"},D.fleet.groups[D.station.shape]+" · пример комплектации RICON · условное изображение");
        paper.removeAttribute("id");paper.removeAttribute("style");paper.setAttribute("width",width);paper.setAttribute("height",sheetH);paper.setAttribute("y",69);
        for(const target of paper.querySelectorAll("[tabindex]")){target.removeAttribute("tabindex");target.removeAttribute("role");target.removeAttribute("aria-label");target.querySelector("title")?.remove()}
        tree.removeAttribute("style");tree.setAttribute("y",start);for(const a of tree.querySelectorAll("a[href]"))a.setAttribute("href","../../prc163-modules/"+a.getAttribute("href"));
        outer.append(paper,tree);
        const nodes=new Set(Object.keys(N));nodes.delete("radio");
        for(const a of tree.querySelectorAll("[data-node]"))nodes.delete(a.dataset.node);
        if(nodes.size)throw Error("Incomplete tree: "+[...nodes]);
        const hints=document.querySelector("#assemblyFeedback").textContent;
        const receipt={id:D.station.id,positions:D.assemblyPorts.length,nodes:Object.keys(N).length,edges:E.length,
          installed:paper.querySelectorAll("[data-glyph]").length,unknownOnly:D.station.slots.every(t=>!D.fleet.interfaces[t].accepts.length)};
        return {svg:new XMLSerializer().serializeToString(outer),receipt};
      });
      assert.equal(result.receipt.id,id);assert(result.receipt.unknownOnly||result.receipt.installed>0);
      if(result.receipt.installed){
        await page.locator("#assemblyBare").click();assert.equal(await page.locator("#assemblyPaper [data-glyph]").count(),0);
        await page.locator("#assemblyUndo").click();assert.equal(await page.locator("#assemblyPaper [data-glyph]").count(),result.receipt.installed);
      }
      assert.equal(errors.length,0,errors.join("\n"));assert.equal(network.length,0);
      fs.writeFileSync(path.join(dir,id+".svg"),result.svg+"\n");receipts.push(result.receipt);
    }
    const result={stations:keys.length,exported:receipts.length,checks:receipts,scriptErrors:errors,network};
    if(process.env.RICON_ATLAS_RECEIPT)fs.writeFileSync(process.env.RICON_ATLAS_RECEIPT,JSON.stringify(result,null,2));
    console.log("Verified "+keys.length+" profiles, exported "+receipts.length+" new SVG sheets.");
  }finally{await browser.close()}
})().catch(err=>{console.error(err);process.exit(1)});

