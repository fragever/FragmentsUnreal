// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
// Diagnostic only: upstream exporter with selected processing stages disabled.
import {readFileSync,writeFileSync,existsSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {parseArgs} from 'node:util';
import {IfcImporter} from '../node_modules/@thatopen/fragments/dist/Importers/IfcImporter/index.mjs';
import {Hasher} from '../node_modules/@thatopen/fragments/dist/Importers/IfcImporter/src/geometry/geometry-hash.mjs';
import {IfcFileReader} from '../node_modules/@thatopen/fragments/dist/Importers/IfcImporter/src/geometry/ifc-file-reader.mjs';
const {values}=parseArgs({options:{input:{type:'string'},output:{type:'string'},'no-hash-dedup':{type:'boolean'},'exact-transforms':{type:'boolean'}}});
if(!values.input || !values.output || existsSync(values.output)) throw new Error('Pass --input and a new --output');
if(values['no-hash-dedup']) {
  const original=Hasher.prototype.hashCoordinates;let serial=0;
  Hasher.prototype.hashCoordinates=function(...args){return `${original.apply(this,args)}-diagnostic-${serial++}`;};
}
if(values['exact-transforms']) IfcFileReader.prototype.decompose=function(m){
  const a=m.elements;
  return {dxx:a[0],dxy:a[1],dxz:a[2],dyx:a[4],dyy:a[5],dyz:a[6],dzx:a[8],dzy:a[9],dzz:a[10],px:a[12],py:a[13],pz:a[14]};
};
const importer=new IfcImporter();
importer.wasm={path:fileURLToPath(new URL('../node_modules/web-ifc/',import.meta.url)),absolute:true};
const bytes=await importer.process({bytes:readFileSync(values.input),raw:true});
writeFileSync(values.output,bytes);
writeFileSync(`${values.output}.diagnostic.json`,JSON.stringify({input:values.input,diagnosticOnly:true,producer:'@thatopen/fragments 3.6.1',noHashDedup:!!values['no-hash-dedup'],exactTransforms:!!values['exact-transforms']},null,2));
