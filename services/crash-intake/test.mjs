import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { webcrypto } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import worker, { validReport } from './worker.mjs';

// Run the Worker's prepared SQL against SQLite so expiry and capped inserts use real database semantics.
globalThis.crypto ??= webcrypto; // Node 18, matching the Worker Web Crypto API.
const sqlite = `import json,sqlite3,sys
path=sys.argv[1]
queries=json.load(sys.stdin)
with sqlite3.connect(path) as db:
 results=[]
 for sql,args in queries:
  cursor=db.execute(sql,args)
  rows=cursor.fetchall()
  names=[column[0] for column in (cursor.description or [])]
  results.append({'rows':rows,'results':[dict(zip(names,row)) for row in rows],'meta':{'changes':cursor.rowcount}})
print(json.dumps(results))`;

function openTestDatabase(dir) {
  function run(queries) {
    const p = spawnSync('python3', ['-c', sqlite, join(dir,'test.db')], {input:JSON.stringify(queries),encoding:'utf8'});
    assert.equal(p.status, 0, p.stderr);
    return JSON.parse(p.stdout);
  }
  for (const migration of ['0000_reports', '0001_inbox_receipts', '0002_memory_experiments', '0003_discord_lab_reports']) {
    const sql = readFileSync(new URL('./drizzle/' + migration + '.sql', import.meta.url), 'utf8');
    run(sql.split('--> statement-breakpoint').map(s => [s.trim(), []]));
  }
  const DB = {
    prepare(query) { return {bind(...args) { return {query,args,run:() => run([[query,args]])[0]}; }}; },
    batch(items) { return run(items.map(i => [i.query, i.args])); },
  };
  return {DB, run};
}

test('public ingestion, private reads, bounded schema, capacity and 72-hour expiry', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'nexia-inbox-'));
  try {
    const {DB, run} = openTestDatabase(dir);
    const r = {schema:'nexia.session-outcome/1',packageVersion:'0.1.2.8',title:'geometry-dash',outcome:'crash',phase:'guest_execution',architecture:'x86_native',reason:'guest_exception',exitCode:null,exceptionCode:0xc0000005,missingApi:false};
    async function call(path, method, value) {
      const req = new Request('https://example.invalid/'+path, {method, headers:{'Content-Type':'application/json'},body:value===undefined ? undefined : JSON.stringify(value)});
      return (await worker.fetch(req, {DB})).status;
    }
    const setup = {...r, reason:'steam_setup_storage', outcome:'launch_failed', phase:'starting',
      architecture:'unknown', exitCode:null, exceptionCode:null, missingApi:false};
    for (const reason of ['steam_setup_bridge_missing','steam_setup_storage','steam_setup_cache_contents',
        'steam_setup_download','steam_setup_integrity','steam_setup_memory','steam_setup_worker','steam_setup_bridge_load',
        'steam_login_runtime','steam_login_local_record','steam_login_disconnect','steam_login_connect',
        'steam_login_confirmation','steam_login_account_mismatch','steam_login_services','steam_login_unfinished']) {
      assert.equal(validReport({...setup, reason}), true, reason);
    }
    for (const field of [{outcome:'crash'}, {phase:'guest_execution'}, {architecture:'x64'}, {missingApi:true},
        {exitCode:0}, {exceptionCode:0}, {events:['guest_read']}, {events:[{launcherSite:5}]}, {events:[]},
        {title:'unreviewed-game'}, {reason:'steam_setup_cancelled'}, {path:'fixture'}, {url:'fixture'}]) {
      assert.equal(validReport({...setup,...field}), false);
    }
    assert.equal(await call('v1/crashes','POST',setup),201);
    assert.deepEqual(run([['SELECT reason,phase,architecture,exit_code,exception_code,events FROM reports',[]]])[0].rows,
      [['steam_setup_storage','starting','unknown',null,null,null]]);
    run([['DELETE FROM reports WHERE reason=?',['steam_setup_storage']]]);
    assert.equal(validReport({...r,outcome:'unknown',reason:'missing_exit_evidence'}),true);
    for (const reason of ['native_missing_import', 'native_call_frame', 'native_pointer_width',
      'native_thread_setup', 'native_wait', 'native_unreported', 'native_missing_crt', 'native_missing_system',
      'native_missing_graphics', 'native_missing_audio', 'native_missing_input', 'native_missing_network', 'native_missing_steam']) {
      const stop = {...r, architecture:'x86_native', outcome:'runtime_failed', reason, exceptionCode:null};
      assert.equal(validReport(stop), true, reason);
      assert.equal(validReport({...stop,architecture:'x64'}), false);
    }
    assert.equal(validReport({...r,reason:'native_thread_setup',phase:'mapping_image',outcome:'launch_failed',exceptionCode:null}), true);
    for (const reason of ['access_read', 'access_write', 'access_execute',
      'main_image_access_read', 'main_image_access_write', 'main_image_access_execute',
      'read_graphics_library', 'read_audio_library', 'read_game_engine', 'read_steam_library',
      'read_launcher', 'read_system_library', 'read_after_gl_probe',
      'read_launcher_startup', 'read_launcher_window', 'read_launcher_input', 'read_launcher_graphics',
      'read_launcher_file', 'read_launcher_module', 'read_launcher_api']) {
      const fault = {...r, architecture:'x64', reason};
      assert.equal(validReport(fault), true, reason);
      assert.equal(validReport({...fault,exceptionCode:null}), false);
      assert.equal(validReport({...fault,outcome:'runtime_failed'}), false);
    }
    assert.equal(await call('v1/crashes','GET'),405);
    assert.equal(await call('reports','GET'),404);
    for (const invalid of [{...r,log:'arbitrary'},{...r,title:'local path'},{...r,packageVersion:'0.0.0.65536'},{...r,outcome:'clean_exit'},{...r,outcome:'unknown',reason:'none'},{...r,packageVersion:'0.1.2.8\n'},{...r,exceptionCode:-1},{...r,missingApi:1}]) {
      assert.equal(validReport(invalid),false);
      assert.equal(await call('v1/crashes','POST',invalid),400);
    }
    assert.equal(await call('v1/crashes','POST',{...r,log:'x'.repeat(1600)}),400);
    const id = '3f3e7324-420c-4a76-816a-59f5b64567fa';
    const send = (body, idValue = id) => worker.fetch(new Request('https://example.invalid/v1/crashes', {
      method:'POST', headers:{'Content-Type':'application/json','X-Nexia-Report-ID':idValue},
      body:JSON.stringify(body)
    }), {DB});
    const logged = {...r, title:'garrys-mod', events:['steam_engine_begin','guest_read','entry_called','guest_exception']};
    const gdWindow = {...r, architecture:'x64', reason:'read_game_engine',
      events:['entry_called','window_class_registered','window_handle_returned','guest_exception']};
    assert.equal(await call('v1/crashes','POST',gdWindow),201);
    assert.deepEqual(run([['SELECT events FROM reports WHERE reason=?',['read_game_engine']]])[0].rows,
      [[JSON.stringify(gdWindow.events)]]);
    run([['DELETE FROM reports WHERE reason=?',['read_game_engine']]]);
    for (const invalid of [{title:'other'}, {architecture:'x86_native'}, {phase:'starting'},
        {events:['window_handle_returned','window_handle_returned']}, {events:[{windowClass:'private'}]}]) {
      assert.equal(validReport({...gdWindow,...invalid}),false);
    }
    const moduleFault = {...r,architecture:'x64',reason:'read_launcher',events:['gl_context_declined',{launcherSite:341}]};
    assert.equal(validReport(moduleFault),true);
    for (const sample of [{...moduleFault,reason:'access_read'}, {...moduleFault,events:[{launcherSite:0}]},
      {...moduleFault,events:[{launcherSite:'file-name'}]}, {...moduleFault,events:[{launcherSite:42,path:'unknown'}]},
      {...moduleFault,events:[{launcherSite:5},{launcherSite:23}]}]) assert.equal(validReport(sample),false);
    const unresolved = {...r, title:'garrys-mod', architecture:'x64', outcome:'error_exit',
      reason:'none', phase:'frame_presented', exitCode:1, exceptionCode:null, missingApi:true,
      events:['entry_called', {sdkImport:65535}, 'guest_exit']};
    assert.equal(await call('v1/crashes','POST',unresolved),201);
    assert.deepEqual(run([['SELECT events FROM reports',[]]])[0].rows, [[JSON.stringify(unresolved.events)]]);
    run([['DELETE FROM reports',[]]]);
    assert.equal(validReport({...unresolved, phase:'guest_execution', events:[{sdkImport:1}]}),true);
    assert.equal(validReport({...unresolved, events:Array(15).fill('guest_read').concat({sdkImport:1})}),true);
    for (const events of [[{sdkImport:1},{launcherSite:42}], [{launcherSite:42},{sdkImport:1}]]) {
      assert.equal(validReport({...moduleFault,missingApi:true,events}),true);
      assert.equal(validReport({...unresolved,events}),false);
    }
    for (const events of [[{sdkImport:1},{sdkImport:2}], [{sdkImport:1,path:'local'}], [{symbol:'private'}],
        [{sdkImport:1,launcherSite:2}], [{sdkImport:'private.dll!name'}], [{sdkImport:'1'}],
        [{sdkImport:0}], [{sdkImport:-1}], [{sdkImport:65536}], [{sdkImport:1.5}], [null],
        Array(16).fill('guest_read').concat({sdkImport:1})]) {
      assert.equal(validReport({...unresolved,events}),false);
    }
    for (const overrides of [{architecture:'x86_native'}, {phase:'mapping_image'}, {phase:'starting'},
        {missingApi:false}, {missingApi:1}]) assert.equal(validReport({...unresolved,...overrides}),false);
    const aborted = {...r, title:'half-life', architecture:'x86_native', outcome:'error_exit', reason:'none',
      exitCode:3, exceptionCode:null, events:['x86_begin','x86_crt_abort','x86_returned']};
    assert.equal(validReport(aborted),true);
    assert.equal(validReport({...aborted,phase:'frame_presented'}),true);
    for (const override of [{phase:'mapping_image'}, {architecture:'x64'}, {architecture:'x86_interpreter'},
        {outcome:'crash'}, {exitCode:1}, {exceptionCode:0xc0000005}, {missingApi:true},
        {events:['x86_crt_abort','x86_crt_abort']}]) assert.equal(validReport({...aborted,...override}),false);
    const first = await send(logged);
    assert.equal(first.status,201);
    assert.equal(first.headers.get('X-Nexia-Receipt'),id);
    const duplicate = await send({...logged});
    assert.equal(duplicate.status,200);
    assert.equal(duplicate.headers.get('X-Nexia-Receipt'),id);
    assert.deepEqual(run([['SELECT title,events FROM reports WHERE receipt=?',[id]]])[0].rows,
      [['garrys-mod',JSON.stringify(logged.events)]]);
    const conflict = await send({...logged,title:'other'});
    assert.equal(conflict.status,409);
    assert.equal(conflict.headers.get('X-Nexia-Receipt'),null);
    for (const events of [[],Array(17).fill('guest_read'),['guest_read ','test-token'],['user@example.com'], [''], 'guest_read']) {
      assert.equal((await send({...r,events})).status,400);
    }
    assert.equal((await send(r,id.toUpperCase())).status,400);
    assert.equal(await call('v1/crashes/'+id,'GET'),404);
    run([['DELETE FROM reports WHERE receipt=?',[id]]]);
    const checkpoint = {schema:'nexia.launch-checkpoint/1',run:'953a12297d2d34341e866c01c55c93ee',
      packageVersion:'0.0.0.0',title:'garrys-mod',phase:'starting',architecture:'unknown',event:'open'};
    const check = update => call('v1/checkpoints','POST',{...checkpoint,...update});
    assert.equal(await call('v1/checkpoints','GET'),405);
    for (const title of ['Garry’s Mod', 'garrys-mod-beta', 4000, '4000']) {
      assert.equal(await call('v1/crashes','POST',{...r,title}),400);
      assert.equal(await check({title}),400);
    }
    assert.equal(await check({secret:'hidden'}),400);
    assert.equal(await check({run:'not-a-run'}),400);
    assert.equal(await check({}),204);
    const initial = run([['SELECT received_at,run_hash,title FROM launch_checkpoints',[]]])[0].rows[0];
    assert.equal(initial[2],'garrys-mod');
    assert.notEqual(initial[1],checkpoint.run);
    assert.equal(initial[1].length,64);
    assert.equal(await check({phase:'guest_execution',architecture:'x64'}),204);
    assert.equal(await check({phase:'frame_presented'}),204);
    assert.equal(await check({phase:'frame_presented',architecture:'x64'}),204);
    assert.equal(await check({phase:'guest_execution',architecture:'x64'}),204);
    assert.deepEqual(run([['SELECT received_at,closed,phase,architecture FROM launch_checkpoints',[]]])[0].rows,
      [[initial[0],0,'frame_presented','x64']]);
    assert.equal(await check({title:'half-life'}),409);
    assert.equal(await check({phase:'frame_presented',architecture:'x86_native'}),409);
    assert.equal(await check({event:'close',title:'other'}),204);
    assert.equal(await check({phase:'frame_presented',architecture:'x64'}),409);
    assert.deepEqual(run([['SELECT closed,package_version,title,phase,architecture FROM launch_checkpoints',[]]])[0].rows,
      [[1,null,null,null,null]]);
    run([['UPDATE launch_checkpoints SET received_at=?',[Math.floor(Date.now()/1000)-72*3600]]]);
    assert.equal(await call('v1/crashes','POST',r),201);
    const now=Math.floor(Date.now()/1000);
    run([['UPDATE reports SET received_at=?',[now-72*3600+60]]]);
    assert.equal(await call('v1/expire','POST'),204);
    const count=()=>run([['SELECT COUNT(*) FROM reports',[]]])[0].rows[0][0];
    assert.equal(count(),1);
    assert.equal(run([['SELECT COUNT(*) FROM launch_checkpoints',[]]])[0].rows[0][0],0);
    run([['UPDATE reports SET received_at=?',[now-72*3600]]]);
    assert.equal(await call('v1/expire','POST'),204);
    assert.equal(count(),0);
    run([[`WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<2048) INSERT INTO reports (received_at,package_version,title,outcome,phase,architecture,reason,missing_api) SELECT ?, '0.0.0.0','other','interrupted','starting','unknown','none',0 FROM n`,[now]]]);
    assert.equal(await call('v1/crashes','POST',r),429);
    assert.equal(count(),2048);
    assert.equal((await send(logged)).status,429);
    run([['DELETE FROM reports WHERE id=(SELECT MIN(id) FROM reports)',[]]]);
    assert.equal((await send(logged)).status,201);
    assert.equal((await send(logged)).status,200); // repeated ACK even at capacity
    assert.equal(count(),2048);
  } finally { rmSync(dir,{recursive:true,force:true}); }
});

test('Discord lab accepts bounded typed observations, protects reads, acknowledges retries and expires reports', async t => {
  const dir = mkdtempSync(join(tmpdir(), 'nexia-lab-inbox-'));
  t.after(() => rmSync(dir, {recursive:true,force:true}));
  const {DB,run} = openTestDatabase(dir);
  const url = 'https://example.invalid/v1/discord-lab';
  const id = '16988bda-007d-4bf8-92fa-49432d604525';
  const event = {surface:'discord',stage:'page_paint',outcome:'empty'};
  const body = {schema:'nexia.discord-lab/1',packageVersion:'0.1.8.1',
    events:[event,{surface:'headset',stage:'native_headset',outcome:'completed'}]};
  const rows = (sql,args=[]) => run([[sql,args]])[0].rows;
  const count = () => rows('SELECT count(*) FROM discord_lab_reports')[0][0];
  const post = (value, receipt=id, env={DB}) => {
    const headers = {'Content-Type':'application/json'};
    if (receipt !== null) headers['X-Nexia-Report-ID'] = receipt;
    return worker.fetch(new Request(url,{method:'POST',headers,body:JSON.stringify(value)}),env);
  };
  assert.equal((await worker.fetch(new Request(url),{DB})).status,405);
  assert.equal((await worker.fetch(new Request(url+'/'+id),{DB})).status,404);
  assert.equal((await post(body,id,{DB,NEXIA_DISCORD_LAB_INTAKE:'0'})).status,404);
  for (const receipt of [null, 'account', id.toUpperCase()]) assert.equal((await post(body,receipt)).status,400);
  for (const invalid of [{...body,url:'sensitive'}, {...body,schema:'nexia.session-outcome/1'},
      {...body,packageVersion:'0.01.2.3'}, {...body,events:[]}, {...body,events:Array(13).fill(event)},
      {...body,events:[null]}, {...body,events:[[event]]}, {...body,events:['session']},
      {...body,events:[{...event,hresult:0}]}, {...body,events:[{...event,url:'private'}]},
      {...body,events:[{...event,stage:'dom_content'}]}, {...body,events:[{...event,outcome:72}]},
      {...body,events:[{...event,surface:'https://example.invalid/'}]}, {...body,events:[{stage:'ready',outcome:'completed'}]}]) {
    assert.equal((await post(invalid)).status,400);
  }
  assert.equal(count(),0);
  const created = await post(body);
  assert.equal(created.status,201);
  assert.equal(created.headers.get('X-Nexia-Receipt'),id);
  const [stored] = rows('SELECT received_at,package_version,events FROM discord_lab_reports');
  assert.deepEqual(stored.slice(1),[body.packageVersion,JSON.stringify(body.events)]);
  const cutoff = Math.floor(Date.now()/1000)-72*3600;
  rows('UPDATE discord_lab_reports SET received_at=?',[cutoff+60]);
  const retry = await post({...body, events:[{outcome:'empty',stage:'page_paint',surface:'discord'},body.events[1]]});
  assert.equal(retry.status,200);
  assert.equal(retry.headers.get('X-Nexia-Receipt'),id);
  assert.equal((await post({...body,events:[...body.events].reverse()})).status,409);
  assert.equal(rows('SELECT received_at FROM discord_lab_reports')[0][0],cutoff+60);
  const long = {...body,events:Array(11).fill({surface:'unknown',stage:'discord_recovery',outcome:'unsupported'})
    .concat({surface:'video',stage:'capture_support',outcome:'unsupported'})};
  assert.equal((await post(long,'794ff5e7-43a2-4afc-b750-e0e2a1b96e7e')).status,201);
  rows(`WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<2046)
    INSERT INTO discord_lab_reports SELECT 'fixture-'||i, unixepoch(), '0.0.0.0','[]','fixture' FROM n`);
  assert.equal((await post(body,'6fd7d7b3-f46f-433b-b83b-3e21284e47a3')).status,429);
  assert.equal((await post(body)).status,200);
  assert.equal(count(),2048);
  rows('UPDATE discord_lab_reports SET received_at=?',[cutoff]);
  const cleanup = await worker.fetch(new Request('https://example.invalid/v1/expire',{method:'POST'}),
    {DB,NEXIA_DISCORD_LAB_INTAKE:'0'});
  assert.equal(cleanup.status,204);
  assert.equal(count(),0);
});

test('temporary experiment switch, strict numeric envelope, private receipts and expiry', async t => {
  const dir = mkdtempSync(join(tmpdir(), 'nexia-memory-inbox-'));
  t.after(() => rmSync(dir, {recursive:true, force:true}));
  const {DB, run} = openTestDatabase(dir);
  const url = 'https://example.invalid/v1/memory-experiments';
  const env = {DB, NEXIA_MEMORY_EXPERIMENT_INTAKE:'1'};
  const id = '3f3e7324-420c-4a76-816a-59f5b64567fa';
  const other = '8f7ec3f1-e0c2-4ca9-a842-0dd48a225c9f';
  const version = '0.1.8.2';
  const headers = {'Content-Type':'application/json', 'X-Nexia-Report-ID':id, 'X-Nexia-Package-Version':version};
  const partial = {schema:'nexia.memory-experiment/1', status:'cancelled', logicalTargetBytes:6442450944,
    evictedBytes:4194304, verifiedBytes:0, storageWrittenBytes:323584, storageReadBytes:0,
    peakArenaCommitBytes:4194304, bookkeepingBytes:671744, lz4Pages:63, rawPages:1,
    appUsageBeforeBytes:200000000, sampledPeakAppUsageBytes:215000000, appLimitBytes:5300000000,
    evictionMs:0, restoreMs:0, slowestVerifiedWindowUs:0};
  const complete = {...partial, status:'verified', logicalTargetBytes:134217728, evictedBytes:134217728,
    verifiedBytes:134217728, storageWrittenBytes:10354688, storageReadBytes:10354688,
    lz4Pages:2016, rawPages:32, evictionMs:297, restoreMs:163, slowestVerifiedWindowUs:5482};
  function post(body, fields = headers, bindings = env) {
    return worker.fetch(new Request(url, {method:'POST', headers:fields, body:JSON.stringify(body)}), bindings);
  }
  function rows(sql, args = []) { return run([[sql, args]])[0].rows; }
  const expireDisabled = () => worker.fetch(new Request('https://example.invalid/v1/expire', {method:'POST'}), {DB});
  const count = () => rows('SELECT count(*) FROM memory_experiments')[0][0];

  assert.equal((await post(partial, headers, {DB})).status, 404);
  assert.equal((await post(partial, headers, {DB, NEXIA_MEMORY_EXPERIMENT_INTAKE:'0'})).status, 404);
  assert.equal((await worker.fetch(new Request(url), env)).status, 405);
  assert.equal((await worker.fetch(new Request(url+'/'+id), env)).status, 404);
  for (const key of ['X-Nexia-Report-ID', 'X-Nexia-Package-Version']) {
    const missing = {...headers};
    delete missing[key];
    assert.equal((await post(partial, missing)).status, 400);
  }
  assert.equal((await post(partial, {...headers,'X-Nexia-Report-ID':id.toUpperCase()})).status, 400);
  assert.equal((await post(partial, {...headers,'X-Nexia-Package-Version':'65536.0.0.0'})).status, 400);
  assert.equal((await post(partial, {...headers,'Content-Type':'text/plain'})).status, 415);
  for (const key of Object.keys(partial)) {
    const missing = {...partial};
    delete missing[key];
    assert.equal((await post(missing)).status, 400);
  }
  for (const bad of [{path:'fixture'}, {deviceId:'fixture'}, {pages:[1]}, {status:'restoring'},
    {schema:'nexia.memory-experiment/2'}, {appLimitBytes:'5300000000'}, {appLimitBytes:1.5},
    {bookkeepingBytes:2**53}, {evictionMs:-1}, {rawPages:true}, {logicalTargetBytes:4096},
    {storageReadBytes:partial.storageWrittenBytes+1}, {status:'verified'}, {note:'x'.repeat(2000)}]) {
    const rejected = await post({...partial,...bad});
    assert.equal(rejected.status, 400);
    assert.equal(rejected.headers.get('X-Nexia-Receipt'), null);
  }
  assert.equal(count(), 0);
  const accepted = await post(partial);
  assert.equal(accepted.status, 201);
  assert.equal(accepted.headers.get('X-Nexia-Receipt'), id);
  assert.equal(await accepted.text(), '');
  const fields = rows('SELECT submitting_package_version,status,logical_target_bytes,raw_pages,app_limit_bytes FROM memory_experiments');
  assert.deepEqual(fields, [[version,'cancelled',6442450944,1,5300000000]]);

  // A resumed send can serialize its fields in another order. It must never
  // refresh retention, change the measurements, or overwrite their build tag.
  const old = Math.floor(Date.now()/1000) - 3600;
  rows('UPDATE memory_experiments SET received_at=?', [old]);
  const retry = await post(Object.fromEntries(Object.entries(partial).reverse()));
  assert.equal(retry.status, 200);
  assert.equal(retry.headers.get('X-Nexia-Receipt'), id);
  assert.deepEqual(rows('SELECT received_at FROM memory_experiments'), [[old]]);
  for (const changed of [await post({...partial,rawPages:2}), await post(partial,{...headers,'X-Nexia-Package-Version':'0.1.8.3'})]) {
    assert.equal(changed.status, 409);
    assert.equal(changed.headers.get('X-Nexia-Receipt'), null);
  }
  assert.equal((await post(complete,{...headers,'X-Nexia-Report-ID':other})).status, 201);
  // Fill with undeliverable fixture keys without making thousands of HTTP calls.
  const existingColumns = rows('PRAGMA table_info(memory_experiments)').map(column => column[1]).filter(name => name !== 'receipt');
  const columns = existingColumns.join(',');
  rows(`WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<2046)
    INSERT INTO memory_experiments (receipt,${columns})
    SELECT 'fixture-'||i,${columns} FROM n, memory_experiments WHERE receipt=?`, [id]);
  assert.equal(count(), 2048);
  assert.equal((await post(partial)).status, 200);
  assert.equal((await post(partial, {...headers,'X-Nexia-Report-ID':'91a4966a-bb95-41d6-88ca-992519a655f9'})).status, 429);

  const cutoff = Math.floor(Date.now()/1000) - 72*3600;
  rows('UPDATE memory_experiments SET received_at=? WHERE receipt<>?', [cutoff,other]);
  rows('UPDATE memory_experiments SET received_at=? WHERE receipt=?', [cutoff+120,other]);
  assert.equal((await expireDisabled()).status, 204);
  assert.deepEqual(rows('SELECT receipt FROM memory_experiments'), [[other]]);
  rows('UPDATE memory_experiments SET received_at=?', [cutoff]);
  assert.equal((await post(partial)).status, 201); // submissions prune their table too
  assert.deepEqual(rows('SELECT receipt FROM memory_experiments'), [[id]]);
});

test('one manually reported live sequence keeps only fixed observations and acknowledges retry', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'nexia-sequence-'));
  try {
    const {DB,run} = openTestDatabase(dir);
    const fixture = {schema:'nexia.half-life-sequence/1', packageVersion:'0.1.2.95',
      mapRead:'c0a0e', graphRead:'missing', presentation:'recent'};
    const id = '42000000-0000-4000-8000-000000000007';
    async function send(body, receipt = id) {
      const headers = {'Content-Type':'application/json'};
      if (receipt) headers['X-Nexia-Report-ID'] = receipt;
      const request = new Request('https://example.invalid/v1/crashes',
        {method:'POST', headers, body:JSON.stringify(body)});
      return worker.fetch(request, {DB});
    }
    assert.equal((await send(fixture, '')).status, 400);
    const first = await send(fixture);
    assert.equal(first.status, 201);
    assert.equal(first.headers.get('X-Nexia-Receipt'), id);
    assert.equal((await send(fixture)).status, 200);
    assert.equal((await send({...fixture,graphRead:'opened'})).status, 409);
    for (const extra of [{raw:'text'}, {mapRead:'custom'}, {presentation:99}, {graphRead:'path'},
                         {mapRead:'unseen'}, {packageVersion:'1.2.3'}, {outcome:'crash'}])
      assert.equal((await send({...fixture,...extra})).status, 400);
    assert.deepEqual(run([['SELECT outcome,reason,events FROM reports',[]]])[0].rows,
      [['reported_stall','player_reported_stall','["map_read_c0a0e","graph_read_missing","presentation_recent"]']]);
  } finally { rmSync(dir, {recursive:true,force:true}); }
});
