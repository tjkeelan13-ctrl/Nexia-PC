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

test('public ingestion, private reads, bounded schema, capacity and 72-hour expiry', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'nexia-inbox-'));
  try {
    function run(queries) {
      const p = spawnSync('python3', ['-c', sqlite, join(dir,'test.db')], {input:JSON.stringify(queries),encoding:'utf8'});
      assert.equal(p.status, 0, p.stderr);
      return JSON.parse(p.stdout);
    }
    for (const migration of ['0000_reports', '0001_inbox_receipts']) {
      const sql = readFileSync(new URL('./drizzle/' + migration + '.sql', import.meta.url), 'utf8');
      run(sql.split('--> statement-breakpoint').map(s => [s.trim(), []]));
    }
    const DB = {
      prepare(query) { return {bind(...args) { return {query,args,run:() => run([[query,args]])[0]}; }}; },
      batch(items) { return run(items.map(i => [i.query, i.args])); },
    };
    const r = {schema:'nexia.session-outcome/1',packageVersion:'0.1.2.8',title:'geometry-dash',outcome:'crash',phase:'guest_execution',architecture:'x86_native',reason:'guest_exception',exitCode:null,exceptionCode:0xc0000005,missingApi:false};
    async function call(path, method, value) {
      const req = new Request('https://example.invalid/'+path, {method, headers:{'Content-Type':'application/json'},body:value===undefined ? undefined : JSON.stringify(value)});
      return (await worker.fetch(req, {DB})).status;
    }
    const setup = {...r, reason:'steam_setup_storage', outcome:'launch_failed', phase:'starting',
      architecture:'unknown', exitCode:null, exceptionCode:null, missingApi:false};
    for (const reason of ['steam_setup_bridge_missing','steam_setup_storage','steam_setup_cache_contents',
        'steam_setup_download','steam_setup_integrity','steam_setup_memory','steam_setup_worker','steam_setup_bridge_load']) {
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
