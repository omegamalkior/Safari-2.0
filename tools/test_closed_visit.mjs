import assert from 'node:assert/strict';
import {mkdtempSync, rmSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {spawnSync} from 'node:child_process';
import {tmpdir} from 'node:os';
let updated, release;
const sent=[];
const delayed=new Promise(resolve=>{ release=resolve; });
globalThis.browser={
    tabs:{onUpdated:{addListener:callback=>{ updated=callback; }}},
    runtime:{sendNativeMessage:async (_name,message)=>{
        await delayed;
        sent.push(message);
    }}
};
await import('../ios/Resources/background.js');
const tab={incognito:false,url:'https://Closed.example:443'};
const delivery=updated(7,{status:'complete'},tab);
delete tab.url; // No open-tab snapshot remains when the mock native receiver resumes.
release();
await delivery;
assert.deepEqual(sent,[{kind:'visit',url:'https://closed.example/'}]);
const dir=mkdtempSync(join(tmpdir(),'s2-closed-'));
try {
    const r=spawnSync(resolve(process.argv[2]),[dir,sent[0].url],{windowsHide:true,encoding:'utf8',timeout:10000});
    if(r.error) throw r.error;
    console.log(r.stdout.trim());
    assert.equal(r.status,0);
} finally { rmSync(dir,{recursive:true,force:true}); }
