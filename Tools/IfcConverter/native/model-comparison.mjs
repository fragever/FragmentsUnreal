// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { Model } from '../node_modules/@thatopen/fragments/dist/Schema/model.mjs';
import { ByteBuffer } from '../node_modules/flatbuffers/js/flatbuffers.js';
import { Matrix4, Vector2, Vector3, ShapeUtils, Triangle, Box3 } from '../node_modules/three/build/three.module.js';
const xyz = p => new Vector3(p.x(), p.y(), p.z());
const sorted = a => a.sort((x, y) => JSON.stringify(x).localeCompare(JSON.stringify(y)));
function transform(t) { const x=xyz(t.xDirection()), y=xyz(t.yDirection()); return new Matrix4().makeBasis(x,y,x.clone().cross(y)).setPosition(xyz(t.position())); }
function entries(a) { return sorted(Array.from({length:a?.dataLength() || 0},(_,i)=>JSON.parse(a.data(i)))); }
function triangulate(shell) {
  const points=Array.from({length:shell.pointsLength()},(_,i)=>xyz(shell.points(i)));
  const big=shell.type()===1;
  const profiles=Array.from({length:big?shell.bigProfilesLength():shell.profilesLength()},(_,i)=>Array.from((big?shell.bigProfiles(i):shell.profiles(i)).indicesArray()));
  const holes=Array.from({length:big?shell.bigHolesLength():shell.holesLength()},(_,i)=>{
    const h=big?shell.bigHoles(i):shell.holes(i); return {profile:h.profileId(),indices:Array.from(h.indicesArray())};
  });
  const triangles=[]; let degenerateProfiles=0;
  profiles.forEach((profile,index)=>{
    if(profile.length<3) { degenerateProfiles++;return; }
    for(const i of profile) assert.ok(i<points.length,'Profile index in bounds');
    const normal=new Vector3();
    for(let i=0;i<profile.length;i++) {
      const a=points[profile[i]],b=points[profile[(i+1)%profile.length]];
      normal.x+=(a.y-b.y)*(a.z+b.z);normal.y+=(a.z-b.z)*(a.x+b.x);normal.z+=(a.x-b.x)*(a.y+b.y);
    }
    if(normal.length()<1e-12) {degenerateProfiles++;return;}
    normal.normalize();
    const axis=new Vector3(1,0,0); if(Math.abs(normal.x)>0.8) axis.set(0,1,0);
    const u=axis.cross(normal).normalize(),v=normal.clone().cross(u);
    const rings=[profile,...holes.filter(h=>h.profile===index).map(h=>h.indices)];
    const projected=rings.map(r=>r.map(i=>{assert.ok(i<points.length,'Hole index in bounds');const p=points[i];return new Vector2(p.dot(u),p.dot(v));}));
    const flat=rings.flat();
    for(const indices of ShapeUtils.triangulateShape(projected[0],projected.slice(1))) {
      const tri=indices.map(i=>points[flat[i]].clone());
      if(tri[1].clone().sub(tri[0]).cross(tri[2].clone().sub(tri[0])).dot(normal)<0) [tri[1],tri[2]]=[tri[2],tri[1]];
      triangles.push(tri);
    }
  });
  return {triangles,degenerateProfiles};
}
export function readModel(path) {
  const buffer=readFileSync(path),m=Model.getRootAsModel(new ByteBuffer(buffer));
  const items=Array.from({length:m.localIdsLength()},(_,i)=>({id:m.localIds(i),category:m.categories(i),attributes:entries(m.attributes(i)),guid:null}));
  const itemMap=new Map(items.map(i=>[i.id,i]));
  for(let i=0;i<m.guidsLength();i++) { const item=itemMap.get(m.guidsItems(i)); assert.ok(item,'GUID target exists');item.guid=m.guids(i); }
  const relations=[];
  for(let i=0;i<m.relationsLength();i++) for(const [name,...targets] of entries(m.relations(i))) relations.push([m.relationsItems(i),name,targets.sort((a,b)=>a-b)]);
  const nodes=[],edges=[];
  function tree(s,inherited,parent=null) {
    const category=s.category() || inherited,id=s.localId();
    if(id!==null) {nodes.push([id,category]);if(parent!==null) edges.push([parent,id]);parent=id;}
    for(let i=0;i<s.childrenLength();i++) tree(s.children(i),category,parent);
  }
  tree(m.spatialStructure(),null);
  const meshes=m.meshes(),coordinates=transform(meshes.coordinates()).invert(),geometries=new Map(),shells=new Map();
  let degenerateProfiles=0;
  for(let i=0;i<meshes.samplesLength();i++) {
    const sample=meshes.samples(i),rep=meshes.representations(sample.representation());
    assert.ok([1,2].includes(rep.representationClass()),'Unsupported representation');
    const matrix=coordinates.clone().multiply(transform(meshes.globalTransforms(meshes.meshesItems(sample.item())))).multiply(transform(meshes.localTransforms(sample.localTransform())));
    const id=m.localIds(sample.item()),material=meshes.materials(sample.material());
    const materialKey=[material.r(),material.g(),material.b(),material.a(),material.renderedFaces()].join(',');
    if(!geometries.has(id)) geometries.set(id,{triangles:[],circles:[],materials:new Map(),bounds:new Box3(),area:0,signedVolume:0});
    const data=geometries.get(id);
    if(rep.representationClass()===2) {
      const extrusion=meshes.circleExtrusions(rep.id()),axes=[];
      const direction=p=>xyz(p).transformDirection(matrix).toArray();
      for(let ai=0;ai<extrusion.axesLength();ai++) {
        const axis=extrusion.axes(ai),parts=[];
        for(let pi=0;pi<axis.partsLength();pi++) {
          const index=axis.order(pi);
          if(axis.parts(pi)===1) {const wire=axis.wires(index);parts.push({wire:[xyz(wire.p1()).applyMatrix4(matrix).toArray(),xyz(wire.p2()).applyMatrix4(matrix).toArray()]});}
          else if(axis.parts(pi)===3) {const curve=axis.circleCurves(index);parts.push({curve:{center:xyz(curve.position()).applyMatrix4(matrix).toArray(),radius:curve.radius(),aperture:curve.aperture(),x:direction(curve.xDirection()),y:direction(curve.yDirection())}});}
          else throw new Error('Unsupported circle-extrusion axis part');
        }
        axes.push(parts);
      }
      data.circles.push({radii:Array.from(extrusion.radiusArray()),axes,material:materialKey});
      const lo=xyz(rep.bbox().min()),hi=xyz(rep.bbox().max());
      for(let k=0;k<8;k++) data.bounds.expandByPoint(new Vector3(k&1?hi.x:lo.x,k&2?hi.y:lo.y,k&4?hi.z:lo.z).applyMatrix4(matrix));
      continue;
    }
    if(!shells.has(rep.id())) {const s=triangulate(meshes.shells(rep.id()));shells.set(rep.id(),s);degenerateProfiles+=s.degenerateProfiles;}
    for(const local of shells.get(rep.id()).triangles) {
      const triangle=local.map(p=>p.clone().applyMatrix4(matrix));
      const area=triangle[1].clone().sub(triangle[0]).cross(triangle[2].clone().sub(triangle[0])).length()/2;
      if(area<1e-14) continue;
      data.area+=area;data.materials.set(materialKey,(data.materials.get(materialKey)||0)+area);
      data.triangles.push(triangle);for(const p of triangle) data.bounds.expandByPoint(p);
    }
  }
  for(const g of geometries.values()) {
    const center=g.bounds.getCenter(new Vector3());
    for(const tri of g.triangles) { const [a,b,c]=tri.map(p=>p.clone().sub(center));g.signedVolume+=a.dot(b.clone().cross(c))/6; }
  }
  return {items:sorted(items),relations:sorted(relations),spatial:{nodes:sorted(nodes),edges:sorted(edges)},geometries,
    counts:{items:items.length,samples:meshes.samplesLength(),shells:meshes.shellsLength(),bigShells:Array.from({length:meshes.shellsLength()},(_,i)=>meshes.shells(i).type()).filter(t=>t===1).length,
      circleExtrusions:meshes.circleExtrusionsLength(),geometryElements:geometries.size,triangles:[...geometries.values()].reduce((s,g)=>s+g.triangles.length,0),degenerateProfiles},
    bytes:buffer.length,metadata:JSON.parse(m.metadata())};
}
function equal(a,b,tolerance=1e-9) {
  if(typeof a==='number' && typeof b==='number') return Math.abs(a-b)<=tolerance*Math.max(1,Math.abs(a),Math.abs(b));
  if(Array.isArray(a)) return Array.isArray(b) && a.length===b.length && a.every((v,i)=>equal(v,b[i],tolerance));
  if(a && typeof a==='object') return b && Object.keys(a).length===Object.keys(b).length && Object.keys(a).every(k=>equal(a[k],b[k],tolerance));
  return a===b;
}
function bvh(tris) {
  const box=new Box3(); for(const t of tris) for(const p of t) box.expandByPoint(p);
  if(tris.length<=12) return {box,tris};
  const size=box.getSize(new Vector3()),axis=size.x>size.y?(size.x>size.z?'x':'z'):(size.y>size.z?'y':'z');
  const ordered=[...tris].sort((a,b)=>(a[0][axis]+a[1][axis]+a[2][axis])-(b[0][axis]+b[1][axis]+b[2][axis]));
  const mid=Math.floor(ordered.length/2);return {box,left:bvh(ordered.slice(0,mid)),right:bvh(ordered.slice(mid))};
}
function distance(point,node,best=Infinity) {
  if(node.box.distanceToPoint(point)>best) return best;
  if(node.tris) { const target=new Vector3();for(const t of node.tris) best=Math.min(best,new Triangle(...t).closestPointToPoint(point,target).distanceTo(point));return best; }
  best=distance(point,node.left,best);return distance(point,node.right,best);
}
function surfaceDistance(from,to) {
  if(!from.length || !to.length) return from.length===to.length?0:Infinity;
  const tree=bvh(to);let max=0;
  const step=Math.max(1,Math.ceil(from.length/256));
  for(let i=0;i<from.length;i+=step) {
    const tri=from[i];for(const p of [...tri,tri[0].clone().add(tri[1]).add(tri[2]).multiplyScalar(1/3)]) max=Math.max(max,distance(p,tree));
  }
  return max;
}
export function compareModels(native,reference) {
  const missingItems=[],extraItems=[],changedItems=[],changedRelations=[];
  const nItems=new Map(native.items.map(i=>[i.id,i])),rItems=new Map(reference.items.map(i=>[i.id,i]));
  for(const [id,item] of rItems) {if(!nItems.has(id)) missingItems.push(id);else if(!equal(nItems.get(id),item)) changedItems.push({id,native:nItems.get(id),reference:item});}
  for(const id of nItems.keys()) if(!rItems.has(id)) extraItems.push(id);
  const nRels=new Map(native.relations.map(r=>[`${r[0]}:${r[1]}`,r])),rRels=new Map(reference.relations.map(r=>[`${r[0]}:${r[1]}`,r]));
  for(const k of new Set([...nRels.keys(),...rRels.keys()])) if(!equal(nRels.get(k),rRels.get(k))) changedRelations.push({key:k,native:nRels.get(k),reference:rRels.get(k)});
  const geometry=[];let matchedGeometry=0;
  for(const id of new Set([...native.geometries.keys(),...reference.geometries.keys()])) {
    const n=native.geometries.get(id),r=reference.geometries.get(id);
    if(!n || !r) {geometry.push({id,missing:n?'reference':'native'});continue;}
    const boundsMatch=n.bounds.min.distanceTo(r.bounds.min)<=1e-4 && n.bounds.max.distanceTo(r.bounds.max)<=1e-4;
    const areaMatch=equal(n.area,r.area,1e-4),volumeMatch=equal(n.signedVolume,r.signedVolume,1e-4);
    const materialsMatch=equal(sorted([...n.materials]),sorted([...r.materials]),1e-4);
    const maxDistance=Math.max(surfaceDistance(n.triangles,r.triangles),surfaceDistance(r.triangles,n.triangles));
    const surfaceMatch=maxDistance<=1e-4,circlesMatch=equal(sorted(n.circles),sorted(r.circles),1e-5);
    if(boundsMatch && areaMatch && volumeMatch && materialsMatch && surfaceMatch && circlesMatch) matchedGeometry++;
    else geometry.push({id,boundsMatch,areaMatch,volumeMatch,materialsMatch,surfaceMatch,circlesMatch,maxSampledDistanceMetres:maxDistance,
      native:{area:n.area,volume:n.signedVolume,triangles:n.triangles.length,bounds:[n.bounds.min.toArray(),n.bounds.max.toArray()],materials:[...n.materials]},
      reference:{area:r.area,volume:r.signedVolume,triangles:r.triangles.length,bounds:[r.bounds.min.toArray(),r.bounds.max.toArray()],materials:[...r.materials]},...(!circlesMatch?{nativeCircles:n.circles,referenceCircles:r.circles}:{})});
  }
  const spatialMatch=equal(native.spatial,reference.spatial);
  const metadataMatch=['schema','names','descriptions','crs'].every(k=>equal(native.metadata[k],reference.metadata[k]));
  return {match:!missingItems.length && !extraItems.length && !changedItems.length && !changedRelations.length && spatialMatch && metadataMatch && !geometry.length,
    native:{counts:native.counts,bytes:native.bytes},reference:{counts:reference.counts,bytes:reference.bytes},
    data:{missingItems,extraItems,changedItems,changedRelations,spatialMatch,metadataMatch,...(!metadataMatch?{nativeMetadata:native.metadata,referenceMetadata:reference.metadata}:{}),...(!spatialMatch?{nativeSpatial:native.spatial,referenceSpatial:reference.spatial}:{})},
    geometry:{matchedElements:matchedGeometry,mismatches:geometry,checks:'bounds, area, oriented volume, material surface areas, bidirectional sampled surface distance (<= 0.1 mm); not exhaustive surface equivalence'}};
}
