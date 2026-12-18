// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
// Classifies serialized triangles at Unreal's float-centimetre storage boundary.
import {readFileSync,writeFileSync} from 'node:fs';
import {Model} from '../node_modules/@thatopen/fragments/dist/Schema/model.mjs';
import {ByteBuffer} from '../node_modules/flatbuffers/js/flatbuffers.js';
import {Vector3} from '../node_modules/three/build/three.module.js';
const results=[];
for(const path of process.argv.slice(2)) {
 const model=Model.getRootAsModel(new ByteBuffer(readFileSync(path))),meshes=model.meshes();
 const counts={path,triangles:0,sourceDegenerate:0,floatStorageDegenerate:0,resurrectedByStorage:0,collapsedByStorage:0,validShortEdges:0};
 for(let si=0;si<meshes.shellsLength();si++) {
  const shell=meshes.shells(si),big=shell.type()===1;
  const holes=new Set(Array.from({length:big?shell.bigHolesLength():shell.holesLength()},(_,i)=>(big?shell.bigHoles(i):shell.holes(i)).profileId()));
  for(let pi=0;pi<(big?shell.bigProfilesLength():shell.profilesLength());pi++) {
   const ids=Array.from((big?shell.bigProfiles(pi):shell.profiles(pi)).indicesArray());if(ids.length!==3 || holes.has(pi))continue;
   counts.triangles++;
   const ps=ids.map(i=>{const p=shell.points(i);return new Vector3(p.x()*100,p.z()*100,p.y()*100);});
   const fs=ps.map(p=>new Vector3(...p.toArray().map(Math.fround)));
   const area=v=>v[1].clone().sub(v[0]).cross(v[2].clone().sub(v[0])).lengthSq();
   if(area(ps)===0) counts.sourceDegenerate++;
   if(area(fs)===0) counts.floatStorageDegenerate++;
   else if(Math.min(ps[0].distanceTo(ps[1]),ps[1].distanceTo(ps[2]),ps[2].distanceTo(ps[0]))<0.001) counts.validShortEdges++;
   if(area(ps)===0 && area(fs)>0) counts.resurrectedByStorage++;
   if(area(ps)>0 && area(fs)===0) counts.collapsedByStorage++;
  }
 }
 results.push(counts);console.log(JSON.stringify(counts));
}
if(process.env.FRAGMENTS_TESS_DIAG_OUTPUT)writeFileSync(process.env.FRAGMENTS_TESS_DIAG_OUTPUT,JSON.stringify(results,null,2));
