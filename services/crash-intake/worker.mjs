// Anonymous write-only compatibility inbox. Sites' owner database tools provide read access.
const retentionSeconds = 3 * 24 * 3600;
const maxBodyBytes = 1024;
const fields = ['schema', 'packageVersion', 'title', 'outcome', 'phase', 'architecture', 'reason', 'exitCode', 'exceptionCode', 'missingApi'];
const titles = new Set(['other', 'half-life', 'geometry-dash', 'garrys-mod']);
const logEvents = new Set(['steam_bridge_loaded', 'steam_engine_begin', 'steam_engine_returned',
  'guest_read', 'x86_begin', 'x86_failed', 'x86_returned', 'image_allocated', 'image_relocated',
  'imports_bound', 'protections_set', 'tls_callbacks', 'entry_called', 'guest_exception',
  'entry_returned', 'guest_exit', 'gl_context_declined']);
const outcomes = new Set(['interrupted', 'error_exit', 'launch_failed', 'runtime_failed', 'crash', 'unknown']);
const phases = new Set(['starting', 'resolving_executable', 'reading_executable', 'mapping_image', 'guest_execution', 'frame_presented']);
const architectures = new Set(['unknown', 'x86_interpreter', 'x86_native', 'x64']);
const nativeStops = new Set(['native_missing_import', 'native_call_frame', 'native_pointer_width',
  'native_thread_setup', 'native_wait', 'native_unreported',
  'native_missing_crt', 'native_missing_system', 'native_missing_graphics', 'native_missing_audio',
  'native_missing_input', 'native_missing_network', 'native_missing_steam']);
const accessFaults = new Set(['access_read', 'access_write', 'access_execute',
  'main_image_access_read', 'main_image_access_write', 'main_image_access_execute',
  'read_graphics_library', 'read_audio_library', 'read_game_engine', 'read_steam_library',
  'read_launcher', 'read_system_library', 'read_after_gl_probe',
  'read_launcher_startup', 'read_launcher_window', 'read_launcher_input', 'read_launcher_graphics',
  'read_launcher_file', 'read_launcher_module', 'read_launcher_api']);
const steamSetupFailures = new Set(['steam_setup_bridge_missing', 'steam_setup_storage', 'steam_setup_cache_contents',
  'steam_setup_download', 'steam_setup_integrity', 'steam_setup_memory', 'steam_setup_worker', 'steam_setup_bridge_load',
  'steam_login_runtime', 'steam_login_local_record', 'steam_login_disconnect', 'steam_login_connect',
  'steam_login_confirmation', 'steam_login_account_mismatch', 'steam_login_services', 'steam_login_unfinished']);
const reasons = new Set(['none', 'title_initialization', 'unreadable_executable', 'invalid_executable',
  'unsupported_image', 'image_allocation', 'image_mapping', 'runtime_failure', 'guest_exception',
  'missing_exit_evidence', ...nativeStops, ...accessFaults, ...steamSetupFailures]);

function matchesReason(r) {
  if (steamSetupFailures.has(r.reason)) {
    return r.outcome === 'launch_failed' && r.phase === 'starting' && r.architecture === 'unknown' &&
      r.exitCode === null && r.exceptionCode === null && r.missingApi === false && !Object.hasOwn(r, 'events');
  }
  if (nativeStops.has(r.reason)) {
    return r.architecture === 'x86_native' && (r.outcome === 'runtime_failed' ||
      (r.reason === 'native_thread_setup' && r.outcome === 'launch_failed'));
  }
  if (accessFaults.has(r.reason)) return r.architecture === 'x64' && r.outcome === 'crash' && r.exceptionCode === 0xc0000005;
  return r.outcome !== 'unknown' || r.reason === 'missing_exit_evidence';
}

function code(value) {
  return value === null || (Number.isInteger(value) && value >= 0 && value <= 0xffffffff);
}

function validVersion(value) {
  return typeof value === 'string' && /^\d{1,5}(\.\d{1,5}){3}$/.test(value) &&
    value.split('.').every(s => String(Number(s)) === s && Number(s) <= 65535);
}

function validEvents(events, report) {
  if (!Array.isArray(events) || !events.length || events.length > 16) return false;
  let hasSite = false;
  let hasSdkImport = false;
  const afterEntry = report.phase === 'guest_execution' || report.phase === 'frame_presented';
  for (const event of events) {
    if (logEvents.has(event)) continue;
    if (event === 'x86_crt_abort') {
      if (events.indexOf(event) !== events.lastIndexOf(event) || report.architecture !== 'x86_native' ||
          !afterEntry || report.outcome !== 'error_exit' || report.exitCode !== 3 ||
          report.exceptionCode !== null || report.missingApi !== false) return false;
      continue;
    }
    if (event === 'window_class_registered' || event === 'window_handle_returned') {
      if (events.indexOf(event) !== events.lastIndexOf(event) ||
          report.title !== 'geometry-dash' || report.architecture !== 'x64' || !afterEntry) return false;
      continue;
    }
    if (!event || typeof event !== 'object' || Array.isArray(event) || report.architecture !== 'x64') return false;
    const keys = Object.keys(event);
    if (keys.length !== 1) return false;
    const key = keys[0];
    const id = event[key];
    if (!Number.isInteger(id) || id < 1 || id > 65535) return false;
    if (key === 'sdkImport') {
      if (hasSdkImport || report.missingApi !== true || !afterEntry) return false;
      hasSdkImport = true;
    } else if (key === 'launcherSite') {
      if (hasSite || report.outcome !== 'crash' || typeof report.reason !== 'string' ||
          !report.reason.startsWith('read_launcher')) return false;
      hasSite = true;
    } else return false;
  }
  return true;
}

export function validReport(r) {
  if (r === null || typeof r !== 'object' || Array.isArray(r)) return false;
  const hasEvents = Object.hasOwn(r, 'events');
  return Object.keys(r).length === fields.length + Number(hasEvents) && fields.every(k => Object.hasOwn(r, k)) &&
    (!hasEvents || validEvents(r.events, r)) &&
    r.schema === 'nexia.session-outcome/1' && validVersion(r.packageVersion) &&
    titles.has(r.title) && outcomes.has(r.outcome) && phases.has(r.phase) && architectures.has(r.architecture) &&
    reasons.has(r.reason) && matchesReason(r) && code(r.exitCode) && code(r.exceptionCode) && typeof r.missingApi === 'boolean';
}

const checkpointPhases = ['starting', 'guest_execution', 'frame_presented'];
const checkpointFields = ['schema', 'run', 'packageVersion', 'title', 'phase', 'architecture', 'event'];
function validCheckpoint(r) {
  return r !== null && typeof r === 'object' && !Array.isArray(r) &&
    Object.keys(r).length === checkpointFields.length && checkpointFields.every(k => Object.hasOwn(r, k)) &&
    r.schema === 'nexia.launch-checkpoint/1' && typeof r.run === 'string' &&
    r.run.length === 32 && /^[a-f0-9]{32}$/.test(r.run) && validVersion(r.packageVersion) &&
    titles.has(r.title) && checkpointPhases.includes(r.phase) && architectures.has(r.architecture) &&
    (r.event === 'open' || r.event === 'close');
}

async function parseBody(request) {
  const reader = request.body?.getReader();
  if (!reader) return null;
  const buffer = new Uint8Array(maxBodyBytes);
  let used = 0;
  try {
    while (true) {
      const {done, value} = await reader.read();
      if (done) break;
      if (used + value.byteLength > buffer.byteLength) { await reader.cancel(); return null; }
      buffer.set(value, used);
      used += value.byteLength;
    }
    return JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(buffer.subarray(0, used)));
  } catch { return null; }
}

function response(status, receipt) {
  const headers = {'Cache-Control': 'no-store'};
  if (receipt) headers['X-Nexia-Receipt'] = receipt;
  return new Response(null, {status, headers});
}
export const pruneSql = 'DELETE FROM reports WHERE received_at <= ?';
const pruneCheckpoints = 'DELETE FROM launch_checkpoints WHERE received_at <= ?';
async function sha256(value) {
  const data = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(value));
  return Array.from(new Uint8Array(data), b => b.toString(16).padStart(2, '0')).join('');
}

const insertReport = `INSERT INTO reports (received_at,package_version,title,outcome,phase,architecture,reason,
    exit_code,exception_code,missing_api,receipt,content_hash,events)
  SELECT ?,?,?,?,?,?,?,?,?,?,?,?,? WHERE (SELECT count(*) FROM reports) < 2048
  ON CONFLICT(receipt) DO NOTHING`;

function validReceiptId(id) {
  return typeof id === 'string' && id.length === 36 &&
    /^[a-f0-9]{8}-[a-f0-9]{4}-4[a-f0-9]{3}-[89ab][a-f0-9]{3}-[a-f0-9]{12}$/.test(id);
}
async function storeReport(db, now, r, id) {
  // A player can report a sequence that stopped while Half-Life is still running.
  // Keep these observations in the private inbox without generating a crash outcome.
  if (r?.schema === 'nexia.half-life-sequence/1') {
    const keys = ['schema', 'packageVersion', 'mapRead', 'graphRead', 'presentation'];
    if (!validReceiptId(id) || Object.keys(r).length !== keys.length || !keys.every(k => Object.hasOwn(r, k)) ||
        !validVersion(r.packageVersion) ||
        !['unseen','other','c0a0','c0a0a','c0a0b','c0a0c','c0a0d','c0a0e','c1a0'].includes(r.mapRead) ||
        !['unseen','missing','opened'].includes(r.graphRead) ||
        !['unseen','recent','older'].includes(r.presentation) ||
        (['unseen','other'].includes(r.mapRead) && r.graphRead !== 'unseen')) return response(400);
    r = {packageVersion:r.packageVersion, title:'half-life', outcome:'reported_stall', phase:'guest_execution',
      architecture:'unknown', reason:'player_reported_stall', exitCode:null, exceptionCode:null, missingApi:false,
      events:['map_read_' + r.mapRead, 'graph_read_' + r.graphRead, 'presentation_' + r.presentation]};
  } else if (!validReport(r) || (id !== null && !validReceiptId(id))) return response(400);
  const values = fields.slice(1).map(k => r[k]);
  const events = r.events ? JSON.stringify(r.events) : null;
  const hash = id === null ? null : await sha256(JSON.stringify([...values, events]));
  const statements = [
    db.prepare(pruneSql).bind(now - retentionSeconds),
    db.prepare(insertReport).bind(now, r.packageVersion, r.title, r.outcome, r.phase, r.architecture,
      r.reason, r.exitCode, r.exceptionCode, Number(r.missingApi), id, hash, events)
  ];
  if (id !== null) statements.push(db.prepare('SELECT content_hash FROM reports WHERE receipt = ?').bind(id));
  const [, inserted, found] = await db.batch(statements);
  if (inserted.meta.changes === 1) return response(201, id);
  const previous = found?.results?.[0];
  if (!previous) return response(429);
  return previous.content_hash === hash ? response(200, id) : response(409);
}

// Phase updates can arrive after a newer phase, or after the OS has sent the close.
// Store a short-lived hash-only tombstone on close. The original retention clock never moves.
const upsertCheckpoint = `INSERT INTO launch_checkpoints
    (run_hash,received_at,closed,package_version,title,phase,architecture)
  SELECT ?,?,?,?,?,?,? WHERE EXISTS(SELECT 1 FROM launch_checkpoints WHERE run_hash = ?)
    OR (SELECT count(*) FROM launch_checkpoints) < 2048
  ON CONFLICT(run_hash) DO UPDATE SET
    closed = excluded.closed, package_version = excluded.package_version, title = excluded.title,
    phase = excluded.phase, architecture = CASE WHEN excluded.closed = 1 OR excluded.architecture != 'unknown'
      THEN excluded.architecture ELSE launch_checkpoints.architecture END
  WHERE launch_checkpoints.closed = 0 AND (excluded.closed = 1 OR (
    launch_checkpoints.package_version = excluded.package_version AND launch_checkpoints.title = excluded.title
    AND (CASE excluded.phase WHEN 'frame_presented' THEN 2 WHEN 'guest_execution' THEN 1 ELSE 0 END) >=
        (CASE launch_checkpoints.phase WHEN 'frame_presented' THEN 2 WHEN 'guest_execution' THEN 1 ELSE 0 END)
    AND (excluded.architecture = launch_checkpoints.architecture OR launch_checkpoints.architecture = 'unknown'
      OR excluded.architecture = 'unknown')))`;

async function storeCheckpoint(db, now, r) {
  if (!validCheckpoint(r)) return response(400);
  const key = await sha256(r.run);
  const close = r.event === 'close';
  const [, , row] = await db.batch([
    db.prepare(pruneCheckpoints).bind(now - retentionSeconds),
    db.prepare(upsertCheckpoint).bind(key, now, Number(close), close ? null : r.packageVersion,
      close ? null : r.title, close ? null : r.phase, close ? null : r.architecture, key),
    db.prepare('SELECT closed,package_version,title,phase,architecture FROM launch_checkpoints WHERE run_hash = ?').bind(key)
  ]);
  const saved = row.results?.[0];
  if (!saved) return response(429);
  if (close) return response(saved.closed === 1 ? 204 : 409);
  const acknowledged = saved.closed === 0 && saved.package_version === r.packageVersion &&
    saved.title === r.title && checkpointPhases.indexOf(saved.phase) >= checkpointPhases.indexOf(r.phase) &&
    (r.architecture === 'unknown' || saved.architecture === r.architecture);
  return response(acknowledged ? 204 : 409);
}

// Temporary synthetic experiment. Keep the wire fields paired with the private table
// so adding another metric always requires both a schema review and a migration.
const memoryMetrics = {
  logicalTargetBytes: 'logical_target_bytes', evictedBytes: 'evicted_bytes', verifiedBytes: 'verified_bytes',
  storageWrittenBytes: 'storage_written_bytes', storageReadBytes: 'storage_read_bytes',
  peakArenaCommitBytes: 'peak_arena_commit_bytes', bookkeepingBytes: 'bookkeeping_bytes',
  lz4Pages: 'lz4_pages', rawPages: 'raw_pages', appUsageBeforeBytes: 'app_usage_before_bytes',
  sampledPeakAppUsageBytes: 'sampled_peak_app_usage_bytes', appLimitBytes: 'app_limit_bytes',
  evictionMs: 'eviction_ms', restoreMs: 'restore_ms', slowestVerifiedWindowUs: 'slowest_verified_window_us'
};
const metricNames = Object.keys(memoryMetrics);
const terminalStatuses = new Set(['verified', 'cancelled', 'storage_unavailable', 'storage_headroom',
  'memory_unavailable', 'short_read', 'write_failed', 'integrity_failure', 'invalid_size']);
const pruneExperiments = 'DELETE FROM memory_experiments WHERE received_at <= ?';
const insertExperiment = `INSERT INTO memory_experiments
    (receipt,received_at,submitting_package_version,status,${Object.values(memoryMetrics).join(',')},content_hash)
  SELECT ?,?,?,?,${metricNames.map(() => '?').join(',')},? WHERE (SELECT count(*) FROM memory_experiments) < 2048
  ON CONFLICT(receipt) DO NOTHING`;

export function validMemoryExperiment(r) {
  if (!r || typeof r !== 'object' || Array.isArray(r) || Object.keys(r).length !== metricNames.length + 2 ||
      r.schema !== 'nexia.memory-experiment/1' || !terminalStatuses.has(r.status) ||
      !metricNames.every(k => Object.hasOwn(r, k) && Number.isSafeInteger(r[k]) && r[k] >= 0)) return false;
  const mib = 1024 * 1024;
  const quick = r.logicalTargetBytes === 128 * mib;
  if ((!quick && r.logicalTargetBytes !== 6144 * mib) ||
      r.verifiedBytes > r.evictedBytes || r.evictedBytes > r.logicalTargetBytes ||
      r.storageReadBytes > r.storageWrittenBytes || r.storageWrittenBytes > (quick ? 16 : 512) * mib ||
      r.peakArenaCommitBytes > 4 * mib || r.lz4Pages + r.rawPages > r.logicalTargetBytes / 65536) return false;
  return r.status !== 'verified' || (r.verifiedBytes === r.logicalTargetBytes &&
    r.storageReadBytes === r.storageWrittenBytes && r.storageReadBytes > 0 &&
    r.lz4Pages + r.rawPages === r.logicalTargetBytes / 65536);
}

async function storeMemoryExperiment(db, now, r, id, version) {
  if (!validReceiptId(id) || !validVersion(version) || !validMemoryExperiment(r)) return response(400);
  const values = [version, r.status, ...metricNames.map(k => r[k])];
  return storeDiagnostic(db, now, id, values, pruneExperiments, insertExperiment,
    'SELECT content_hash FROM memory_experiments WHERE receipt = ?');
}

// The browser lab has its own retention/capacity and accepts only these enums.
const labSurfaces = new Set(['unknown', 'discord', 'headset', 'video']);
const labStages = new Set(['layout', 'runtime', 'configure', 'navigate', 'discord_controls', 'discord_recovery',
  'clear_data', 'ready', 'page_options', 'page_pointer', 'microphone', 'screen_picker', 'screen_preview',
  'native_headset', 'capture_support', 'page_paint', 'page_script', 'page_network', 'page_document']);
const labOutcomes = new Set(['started', 'failed', 'timed_out', 'cancelled', 'completed', 'unsupported',
  'denied', 'unavailable', 'empty', 'no_frame']);
const pruneLab = 'DELETE FROM discord_lab_reports WHERE received_at <= ?';
const insertLab = `INSERT INTO discord_lab_reports (receipt,received_at,package_version,events,content_hash)
  SELECT ?,?,?,?,? WHERE (SELECT count(*) FROM discord_lab_reports) < 2048
  ON CONFLICT(receipt) DO NOTHING`;

function exactKeys(data, keys) {
  return data !== null && typeof data === 'object' && !Array.isArray(data) &&
    Object.keys(data).length === keys.length && keys.every(key => Object.hasOwn(data, key));
}

async function storeDiscordLab(db, now, r, id) {
  if (!validReceiptId(id) || !exactKeys(r, ['schema', 'packageVersion', 'events']) ||
      r.schema !== 'nexia.discord-lab/1' || !validVersion(r.packageVersion) ||
      !Array.isArray(r.events) || r.events.length < 1 || r.events.length > 12) return response(400);
  const events = [];
  for (const event of r.events) {
    if (!exactKeys(event, ['surface', 'stage', 'outcome']) || !labSurfaces.has(event.surface) ||
        !labStages.has(event.stage) || !labOutcomes.has(event.outcome)) return response(400);
    // Normalize key order for idempotent retries. Keep the original event sequence.
    events.push({surface:event.surface, stage:event.stage, outcome:event.outcome});
  }
  return storeDiagnostic(db, now, id, [r.packageVersion, JSON.stringify(events)], pruneLab, insertLab,
    'SELECT content_hash FROM discord_lab_reports WHERE receipt = ?');
}

async function storeDiagnostic(db, now, id, values, prune, insert, lookup) {
  const hash = await sha256(JSON.stringify(values));
  const [, inserted, found] = await db.batch([
    db.prepare(prune).bind(now - retentionSeconds),
    db.prepare(insert).bind(id, now, ...values, hash),
    db.prepare(lookup).bind(id)
  ]);
  if (inserted.meta.changes === 1) return response(201, id);
  if (!found.results?.length) return response(429);
  return found.results[0].content_hash === hash ? response(200, id) : response(409);
}

export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname;
    const experiment = path === '/v1/memory-experiments';
    const lab = path === '/v1/discord-lab';
    if (experiment && env.NEXIA_MEMORY_EXPERIMENT_INTAKE !== '1') return response(404);
    if (lab && env.NEXIA_DISCORD_LAB_INTAKE === '0') return response(404);
    if (!lab && !experiment && !['/v1/crashes', '/v1/checkpoints', '/v1/expire'].includes(path)) return response(404);
    if (request.method !== 'POST') return response(405);
    const now = Math.floor(Date.now() / 1000);
    try {
      if (path === '/v1/expire') {
        await env.DB.batch([pruneSql, pruneCheckpoints, pruneExperiments, pruneLab].map(sql => env.DB.prepare(sql).bind(now - retentionSeconds)));
        return response(204);
      }
      if (request.headers.get('Content-Type')?.split(';')[0].trim().toLowerCase() !== 'application/json') return response(415);
      if (Number(request.headers.get('Content-Length')) > maxBodyBytes) return response(413);
      const r = await parseBody(request);
      if (lab) return await storeDiscordLab(env.DB, now, r, request.headers.get('X-Nexia-Report-ID'));
      if (experiment) return await storeMemoryExperiment(env.DB, now, r,
        request.headers.get('X-Nexia-Report-ID'), request.headers.get('X-Nexia-Package-Version'));
      return path === '/v1/checkpoints' ? await storeCheckpoint(env.DB, now, r)
        : await storeReport(env.DB, now, r, request.headers.get('X-Nexia-Report-ID'));
    } catch { return response(503); }
  }
};
