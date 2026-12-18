// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync,rmSync,readFileSync,writeFileSync,existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join,dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { readModel,compareModels } from './model-comparison.mjs';
const here=dirname(fileURLToPath(import.meta.url)),executable=process.env.FRAGMENTS_NATIVE_PROOF_EXE;
const openingFixture=join(here,'../../../Intermediate/NativeIfcProof/public-fixtures/IfcOpenHouse_IFC4.ifc');
const officeFixture=join(here,'../../../Intermediate/NativeIfcProof/public-fixtures/Office_A_20110811.ifc');
test('native winding matches raw IFC; office differences are limited to reference rounding', {skip:!executable || !existsSync(officeFixture)}, t=>{
  const parent=mkdtempSync(join(tmpdir(),'fragments-native-winding-'));
  t.after(()=>rmSync(parent,{recursive:true,force:true}));
  const output=join(parent,'comparison');
  const r=spawnSync(process.execPath,[join(here,'compare-models.mjs'),'--executable',executable,'--output-dir',output,'--input',officeFixture],{encoding:'utf8',timeout:120000,windowsHide:true});
  assert.ifError(r.error);assert.equal(r.status,1);
  const report=JSON.parse(readFileSync(join(output,'comparison-summary.json'))).cases[0].comparison;
  assert.ok(report,'Comparison completed');
  assert.deepEqual(report.geometry.mismatches.map(g=>g.id).sort((a,b)=>a-b),[180,42268,42271,42272,42273]);
  assert.ok(report.geometry.mismatches.every(g=>g.volumeMatch));
  assert.equal(report.data.changedItems.length,0);
});
test('mapped walls with distinct openings must not reuse the same processed mesh', {skip:!executable || !existsSync(openingFixture)}, t=>{
  const parent=mkdtempSync(join(tmpdir(),'fragments-native-openings-'));
  t.after(()=>rmSync(parent,{recursive:true,force:true}));
  const output=join(parent,'comparison');
  const r=spawnSync(process.execPath,[join(here,'compare-models.mjs'),'--executable',executable,'--output-dir',output,'--input',openingFixture],{encoding:'utf8',timeout:120000,windowsHide:true});
  assert.ifError(r.error);
  assert.equal(r.status,1,'The two known reference roof-face differences stay visible');
  const report=JSON.parse(readFileSync(join(output,'comparison-summary.json'))).cases[0].comparison;
  assert.ok(report,'Comparison completed');
  assert.deepEqual(report.geometry.mismatches.map(g=>g.id).sort((a,b)=>a-b),[189,190]);
  assert.equal(report.data.changedItems.length,0);
  const native=readModel(join(output,'0-IfcOpenHouse_IFC4/native.frag')),reference=readModel(join(output,'0-IfcOpenHouse_IFC4/reference.frag'));
  assert.ok(Math.abs(native.geometries.get(281).area-reference.geometries.get(281).area)<1e-4);
});
test('native multi-element IFC preserves typed properties, quantities, material links and rotated instances', {skip:!executable}, t=>{
  const parent=mkdtempSync(join(tmpdir(),'fragments-native-building-'));
  t.after(()=>rmSync(parent,{recursive:true,force:true}));
  const output=join(parent,'models');
  const r=spawnSync(process.execPath,[join(here,'compare-models.mjs'),'--executable',executable,'--output-dir',output,'--input',join(here,'../test/fixtures/native-building.ifc')],{encoding:'utf8',timeout:120000,windowsHide:true});
  assert.ifError(r.error);assert.equal(r.status,0,r.stdout+r.stderr);
  const report=JSON.parse(readFileSync(join(output,'comparison-summary.json')));
  assert.equal(report.allMatch,true);
  const native=readModel(join(output,'0-native-building/native.frag')),reference=readModel(join(output,'0-native-building/reference.frag'));
  assert.equal(native.counts.samples,6);assert.equal(native.counts.shells,1);
  assert.equal(new Set(native.items.map(i=>i.category)).has('IFCDOOR'),true);
  assert.equal(native.items.find(i=>i.id===53).attributes.find(a=>a[0]==='NominalValue')[1],false);
  assert.equal(native.items.find(i=>i.id===54).attributes.find(a=>a[0]==='NominalValue')[1],0.625);
  assert.equal(native.items.find(i=>i.id===55).attributes.find(a=>a[0]==='NominalValue')[1],7);
  assert.equal(native.items.find(i=>i.id===205).attributes.find(a=>a[0]==='NominalValue')[1],true);
  assert.equal(native.metadata.crs.name,'EPSG:25832');assert.equal(native.metadata.crs.mapConversion.eastings,600000);
  assert.deepEqual(native.items.find(i=>i.id===56).attributes.find(a=>a[0]==='ListValues')[1],['A','B']);
  assert.equal(native.items.find(i=>i.id===57).attributes.find(a=>a[0]==='AreaValue')[1],12);
  assert.ok(native.relations.some(r=>r[0]===40 && r[1]==='HasAssociations' && r[2].includes(200)));
  assert.ok(native.relations.some(r=>r[0]===40 && r[1]==='IsDefinedBy' && r[2].includes(220)));
  assert.ok(native.geometries.get(60).bounds.min.distanceTo(native.geometries.get(40).bounds.min)>5);
  const wall=native.geometries.get(60);const a=wall.triangles[0][0];a.x+=0.1;
  assert.equal(compareModels(native,reference).match,false,'Surface/area change must fail comparison');
});
test('native BIG shells preserve more than 65535 geometry points', {skip:!executable}, t=>{
  const parent=mkdtempSync(join(tmpdir(),'fragments-native-big-'));
  t.after(()=>rmSync(parent,{recursive:true,force:true}));
  const points=[],indices=[];
  for(let i=0;i<22000;i++) {
    points.push(`(${i*2}.,0.,0.)`,`(${i*2+1}.,0.,0.)`,`(${i*2}.,1.,0.)`);
    indices.push(`(${i*3+1},${i*3+2},${i*3+3})`);
  }
  let source=readFileSync(join(here,'../test/fixtures/wall.ifc'),'utf8');
  source=source.replace("'SweptSolid',(#23)","'Tessellation',(#202)").replace('ENDSEC;\nEND-ISO-10303-21;',
    `#200=IFCCARTESIANPOINTLIST3D((${points.join(',')}));\n#202=IFCTRIANGULATEDFACESET(#200,$,.F.,(${indices.join(',')}),$);\nENDSEC;\nEND-ISO-10303-21;`);
  // The committed fixture may use CRLF in a Windows checkout.
  if(!source.includes('#202=')) source=source.replace(/ENDSEC;\r?\nEND-ISO-10303-21;/,
    `#200=IFCCARTESIANPOINTLIST3D((${points.join(',')}));\n#202=IFCTRIANGULATEDFACESET(#200,$,.F.,(${indices.join(',')}),$);\nENDSEC;\nEND-ISO-10303-21;`);
  const input=join(parent,'big.ifc'),output=join(parent,'comparison');writeFileSync(input,source);
  const r=spawnSync(process.execPath,[join(here,'compare-models.mjs'),'--executable',executable,'--output-dir',output,'--input',input],{encoding:'utf8',timeout:120000,windowsHide:true});
  assert.ifError(r.error);assert.equal(r.status,0,r.stdout+r.stderr);
  const native=readModel(join(output,'0-big/native.frag'));
  assert.equal(native.counts.triangles,22000);
  assert.equal(native.counts.bigShells,1);
});
