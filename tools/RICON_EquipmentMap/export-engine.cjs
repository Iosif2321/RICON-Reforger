// Export the same per-station inventory and port restrictions that the drawing uses.
"use strict";
const fs = require("node:fs"), path = require("node:path"), assert = require("node:assert/strict");
const {buildStationModel} = require("./fleet-view.js");
const root = path.resolve(__dirname, "../..");
const page = fs.readFileSync(path.join(root, "docs/plan/agy-comms/prc163-modules/equipment-map.html"), "utf8");
const source = JSON.parse(page.match(/<script id="model" type="application\/json">([\s\S]*?)<\/script>/)[1]);
const aliases = {g457:"Радиоадаптер Glenair TS8-457",g458:"Радиоадаптер Glenair TS8-458",g480:"Радиоадаптер Glenair TS8-480",
  peer163:"Вторая AN/PRC-163",drawnCharger:"Зарядное место RF-5853","secondary-intercom":"Дополнительный переговорный блок INVISIO"};
const portRows = [], portIds = new Map(), profiles = new Map(), variants = [], groups = source.fleet.groups;
const quote = s => JSON.stringify(String(s));
function row(...fields) {
  for (const f of fields) assert(!String(f).includes("|") && !String(f).includes("\n"));
  return fields.join("|");
}
function housing(group, name) {
  if (["packdial","packdigital","mesh","desktop","rx"].includes(group)) return "box";
  if (["vehicle","air","rack","case","dock","relay"].includes(group)) return "crate";
  if (group) return "bottle";
  if (/хаб|навигатор|gps-приёмник|навигационный приёмник|спутниковый модуль/i.test(name)) return "brick";
  if (/кабел|жгут|штыр|фидер|удлинител|антенна/i.test(name)) return "rod";
  if (/адаптер|клипс|зажим|карт[аы] пам|вкладыш|заглуш/i.test(name)) return "small";
  if (/компьютер|бортов|концентратор|кейс|рама|стойк|переговорный блок|зарядн.*станц/i.test(name)) return "box";
  return "brick";
}
for (const station of ["prc163", ...Object.keys(source.fleet.stations)]) {
  const d = {nodes:source.nodes, edges:source.edges, labels:source.labels, fleet:source.fleet, portCatalog:structuredClone(source.portCatalog)};
  if (station !== "prc163") buildStationModel(d, station);
  const cat = d.portCatalog, parts = d.library || d.nodes;
  const visited = new Set(), queue = ["radio"];
  function slots(key) {
    const host = cat.devices[key];
    if (!host) return [];
    return [...(host.inherits ? slots(host.inherits).filter(s=>!host.omit?.includes(s.key)) : []), ...(host.slots || [])];
  }
  for (let i=0; i<queue.length; i++) {
    const key = queue[i];
    if (visited.has(key)) continue;
    visited.add(key);
    const isRoot = key === "radio", id = isRoot ? "station-"+station : key;
    const group = isRoot ? (d.station?.shape || "keypad") : "";
    const name = isRoot ? (d.station?.name || "AN/PRC-163 Falcon IV") : (aliases[key] || parts[key]?.name);
    assert(name, id);
    const ports = slots(key).map(s=>{
      const choices = s.only || cat.interfaces[s.type].accepts;
      const alt = s.typeByRootPort || {};
      assert(Object.keys(alt).every(k=>k==="RF2"));
      const rf2 = alt.RF2 ? cat.interfaces[alt.RF2].accepts : [];
      queue.push(...choices, ...rf2);
      const record = row(s.key,s.label,s.type,choices.join(","),(s.occupiedFrom||[]).join(","),rf2.join(","),s.atlasProof||"");
      if (!portIds.has(record)) { portIds.set(record,portRows.length); portRows.push(record); }
      return portIds.get(record);
    }).join(",");
    if (!profiles.has(id)) profiles.set(id,{name,group,body:housing(group,name),ports});
    else if (profiles.get(id).ports !== ports) variants.push(row(station,id,ports));
  }
}
const table = (name, rows) => " "+name+" {\n"+rows.map(s=>"  "+quote(s)).join("\n")+"\n }";
const conf = ["RICON_AtlasCatalog {",table("m_aGroups",Object.entries(groups).map(([k,v])=>row(k,v))),
  table("m_aPortRows",portRows),table("m_aItemRows",[...profiles].map(([id,p])=>row(id,p.name,p.group,p.body,p.ports))),
  table("m_aVariants",variants),"}",""].join("\n");
const file = path.join(root,"addons/RICON_Core/Configs/RICON/EquipmentAtlas.conf");
if (process.argv.includes("--check")) assert.equal(fs.readFileSync(file,"utf8").replace(/\r\n/g,"\n"),conf);
else { fs.mkdirSync(path.dirname(file),{recursive:true}); fs.writeFileSync(file,conf); }
console.log("Profiles",Object.keys(source.fleet.stations).length+1,"items including stations",profiles.size,"port definitions",portRows.length,"context overrides",variants.length);
