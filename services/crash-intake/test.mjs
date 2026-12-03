import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import worker, { validReport } from './worker.mjs';

// Run the Worker's prepared SQL against SQLite so expiry and capped inserts use real database semantics.
const sqlite = `import json,sqlite3,sys
path=sys.argv[1]
queries=json.load(sys.stdin)
with sqlite3.connect(path) as db:
 results=[]
 for sql,args in queries:
  cursor=db.execute(sql,args)
  results.append({'rows':cursor.fetchall(),'meta':{'changes':cursor.rowcount}})
print(json.dumps(results))`;

test('public ingestion, private reads, bounded schema, capacity and 72-hour expiry', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'nexia-inbox-'));
  try {
    function run(queries) {
      const p = spawnSync('python3', ['-c', sqlite, join(dir,'test.db')], {input:JSON.stringify(queries),encoding:'utf8'});
      assert.equal(p.status, 0, p.stderr);
      return JSON.parse(p.stdout);
    }
    const sql = readFileSync(new URL('./drizzle/0000_reports.sql', import.meta.url), 'utf8');
    run(sql.split('--> statement-breakpoint').map(s => [s.trim(), []]));
    const DB = {
      prepare(query) { return {bind(...args) { return {query,args,run:() => run([[query,args]])[0]}; }}; },
      batch(items) { return run(items.map(i => [i.query, i.args])); },
    };
    const r = {schema:'nexia.session-outcome/1',packageVersion:'0.1.2.8',title:'geometry-dash',outcome:'crash',phase:'guest_execution',architecture:'x86_native',reason:'guest_exception',exitCode:null,exceptionCode:0xc0000005,missingApi:false};
    async function call(path, method, value) {
      const req = new Request('https://example.invalid/'+path, {method, headers:{'Content-Type':'application/json'},body:value===undefined ? undefined : JSON.stringify(value)});
      return (await worker.fetch(req, {DB})).status;
    }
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
    assert.equal(await call('v1/crashes','POST',r),201);
    const now=Math.floor(Date.now()/1000);
    run([['UPDATE reports SET received_at=?',[now-72*3600+60]]]);
    assert.equal(await call('v1/expire','POST'),204);
    const count=()=>run([['SELECT COUNT(*) FROM reports',[]]])[0].rows[0][0];
    assert.equal(count(),1);
    run([['UPDATE reports SET received_at=?',[now-72*3600]]]);
    assert.equal(await call('v1/expire','POST'),204);
    assert.equal(count(),0);
    run([[`WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<2048) INSERT INTO reports (received_at,package_version,title,outcome,phase,architecture,reason,missing_api) SELECT ?, '0.0.0.0','other','interrupted','starting','unknown','none',0 FROM n`,[now]]]);
    assert.equal(await call('v1/crashes','POST',r),429);
    assert.equal(count(),2048);
  } finally { rmSync(dir,{recursive:true,force:true}); }
});
