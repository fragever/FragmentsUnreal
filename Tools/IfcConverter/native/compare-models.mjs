// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { readFileSync,writeFileSync,mkdirSync,existsSync } from 'node:fs';
import { dirname,resolve,join,basename } from 'node:path';
import { fileURLToPath,pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';
import { performance } from 'node:perf_hooks';
import { readModel,compareModels } from './model-comparison.mjs';
const here=dirname(fileURLToPath(import.meta.url)),root=resolve(here,'../../..');
const {values}=parseArgs({options:{input:{type:'string',multiple:true},executable:{type:'string'},'output-dir':{type:'string'}}});
assert.ok(values.input?.length && values.executable && values['output-dir'],'Pass --input (repeatable), --executable and a new --output-dir');
const output=resolve(values['output-dir']);assert.ok(!existsSync(output),'Output directory exists');mkdirSync(output,{recursive:true});
const executable=resolve(values.executable),hash=data=>createHash('sha256').update(data).digest('hex');
const json=(path,data)=>writeFileSync(path,JSON.stringify(data,null,2)+'\n');
const report={targetSchema:'3.6.1',generator:'FragmentsUnreal/native-ifc-experimental',cases:[]};
function run(command,args,log) {
  const start=performance.now();
  const r=spawnSync(command,args,{cwd:root,encoding:'utf8',timeout:600000,maxBuffer:32*1024*1024,windowsHide:true,env:{...process.env,NODE_OPTIONS:'',NODE_PATH:''}});
  json(log,{status:r.status,error:r.error?.message,signal:r.signal,stdout:r.stdout,stderr:r.stderr});
  assert.ifError(r.error);assert.equal(r.status,0,`${basename(log)}: ${r.stderr}`);return performance.now()-start;
}
for(const [index,path] of values.input.entries()) {
  const input=resolve(path),name=`${index}-${basename(path,'.ifc')}`,record={name,input};report.cases.push(record);
  const folder=join(output,name);mkdirSync(folder);
  try {
    record.sourceBytes=readFileSync(input).length;record.sourceSha256=hash(readFileSync(input));
    const native=join(folder,'native.frag'),reference=join(folder,'reference.frag');
    record.referenceMs=run(process.execPath,['--import',pathToFileURL(join(here,'../test/offline.mjs')).href,join(here,'../convert.mjs'),'--input',input,'--output',reference,'--raw'],join(folder,'reference.log.json'));
    record.nativeMs=run(executable,[input,native],join(folder,'native.log.json'));
    for(const [name,path] of [['native',native],['reference',reference]]) run(executable,['--verify',path],join(folder,`${name}-verify.log.json`));
    const nativeModel=readModel(native),referenceModel=readModel(reference);
    record.comparison=compareModels(nativeModel,referenceModel);
    const referenceManifestPath=`${reference}.conversion.json`;
    const referenceManifest=JSON.parse(readFileSync(referenceManifestPath));
    referenceManifest.proofExpectedSamples=referenceModel.counts.samples;
    json(referenceManifestPath,referenceManifest);
    json(join(folder,'comparison.json'),record.comparison);
    record.status=record.comparison.match?'match':'differences';
    json(`${native}.conversion.json`,{manifestVersion:1,nativeProof:true,generator:report.generator,targetSchema:'3.6.1',
      dependencies:{'web-ifc':'0.0.77'},input:{path:input,sha256:record.sourceSha256},output:{sha256:hash(readFileSync(native))},
      proofExpectedSamples:nativeModel.counts.samples,validation:record.comparison.match?'strict-schema-and-comparison-passed':'strict-schema-passed; comparison-differences'});
  } catch(error) {record.status='failed';record.error=error.stack;}
  json(join(output,'comparison-summary.json'),report);
  console.log(JSON.stringify({name,status:record.status,items:record.comparison?.native.counts.items,geometryMatched:record.comparison?.geometry.matchedElements,
    geometryDifferences:record.comparison?.geometry.mismatches.length,changedItems:record.comparison?.data.changedItems.length,error:record.error}));
}
report.complete=true;report.allMatch=report.cases.every(c=>c.status==='match');
json(join(output,'comparison-summary.json'),report);
if(!report.allMatch) process.exitCode=1;
