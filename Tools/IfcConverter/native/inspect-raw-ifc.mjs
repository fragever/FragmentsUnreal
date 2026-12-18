// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
// Diagnostic: measures web-ifc/WASM triangles before Fragments profile processing.
import {readFileSync,writeFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {parseArgs} from 'node:util';
import {IfcAPI,LogLevel} from '../node_modules/web-ifc/web-ifc-api-node.js';
import {Matrix4,Vector3,Box3} from '../node_modules/three/build/three.module.js';
const {values}=parseArgs({options:{input:{type:'string'},ids:{type:'string'},output:{type:'string'}}});
if(!values.input || !values.ids || !values.output) throw new Error('Pass --input, --ids (comma separated), --output');
const api=new IfcAPI();api.SetWasmPath(fileURLToPath(new URL('../node_modules/web-ifc/',import.meta.url)),true);await api.Init();api.SetLogLevel(LogLevel.LOG_LEVEL_OFF);
const model=api.OpenModel(readFileSync(values.input),{COORDINATE_TO_ORIGIN:true});
const records=[];
try {
  api.StreamMeshes(model,values.ids.split(',').map(Number),mesh=>{
    const record={id:mesh.expressID,triangles:0,area:0,determinants:[]},allTriangles=[],box=new Box3();
    for(let i=0;i<mesh.geometries.size();i++) {
      const placed=mesh.geometries.get(i),geometry=api.GetGeometry(model,placed.geometryExpressID);
      try {
        const vertices=api.GetVertexArray(geometry.GetVertexData(),geometry.GetVertexDataSize()),indices=api.GetIndexArray(geometry.GetIndexData(),geometry.GetIndexDataSize()),matrix=new Matrix4().fromArray(placed.flatTransformation);
        record.determinants.push(matrix.determinant());
        for(let j=0;j<indices.length;j+=3) {
          const [a,b,c]=Array.from(indices.subarray(j,j+3),index=>new Vector3(vertices[index*6],vertices[index*6+1],vertices[index*6+2]).applyMatrix4(matrix));
          record.area+=b.clone().sub(a).cross(c.clone().sub(a)).length()/2;record.triangles++;
          allTriangles.push([a,b,c]);for(const p of [a,b,c]) box.expandByPoint(p);
        }
      } finally {geometry.delete();}
    }
    const center=box.getCenter(new Vector3());record.signedVolume=0;
    for(const tri of allTriangles) {const [a,b,c]=tri.map(p=>p.clone().sub(center));record.signedVolume+=a.dot(b.clone().cross(c))/6;}
    records.push(record);
  });
} finally {api.CloseModel(model);api.Dispose();}
writeFileSync(values.output,JSON.stringify({input:values.input,stage:'raw web-ifc 0.0.77 before Fragments processing',records},null,2)+'\n');
console.log(JSON.stringify(records));
