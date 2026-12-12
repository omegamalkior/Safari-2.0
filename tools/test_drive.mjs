import assert from 'node:assert/strict';
import {mkdtempSync, readFileSync, writeFileSync, rmSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {spawnSync} from 'node:child_process';
import {tmpdir} from 'node:os';
let listener;
const sent=[];
globalThis.browser={tabs:{onUpdated:{addListener:cb=>listener=cb}},
    runtime:{sendNativeMessage:async(name,e)=>sent.push(e)}};
await import('../ios/Resources/background.js');
for (const [url, incognito, status] of [
    ['https://private.example',true,'complete'],
    ['https://unspecified.example',undefined,'complete'],
    ['file:///dummy',false,'complete'],
    ['https://user:pass@site.example/',false,'complete'],
    ['https://loading.example',false,'loading'],
    ['https://phone.example/first',false,'complete']])
    await listener(1,{status},{url,incognito});
assert.deepEqual(sent,[{kind:'visit',url:'https://phone.example/first'}]);
console.log('PASS simulated Safari extension events');
const dir=mkdtempSync(join(tmpdir(),'s2-fixture-'));
try {
    writeFileSync(join(dir,'.synthetic-test'),'');
    writeFileSync(join(dir,'s2-ios-phone.tsv'),'20\t'+sent[0].url+'\n');
    let r=spawnSync(resolve(process.argv[2]),[dir],{windowsHide:true,encoding:'utf8'});
    assert.equal(r.status,0);
    console.log(r.stdout.trim());
    assert.equal(readFileSync(join(dir,'s2-win-pc1.tsv'),'utf8'),'30\thttps://desktop.example/\n');
} finally { rmSync(dir,{recursive:true,force:true}); }
