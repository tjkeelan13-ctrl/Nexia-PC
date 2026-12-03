// Anonymous write-only compatibility inbox. Sites' owner database tools provide read access.
const retentionSeconds = 3 * 24 * 3600;
const maxBodyBytes = 1024;
const fields = ['schema', 'packageVersion', 'title', 'outcome', 'phase', 'architecture', 'reason', 'exitCode', 'exceptionCode', 'missingApi'];
const titles = new Set(['other', 'half-life', 'geometry-dash']);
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
const reasons = new Set(['none', 'title_initialization', 'unreadable_executable', 'invalid_executable',
  'unsupported_image', 'image_allocation', 'image_mapping', 'runtime_failure', 'guest_exception',
  'missing_exit_evidence', ...nativeStops, ...accessFaults]);

function matchesReason(r) {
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

export function validReport(r) {
  return r !== null && typeof r === 'object' && !Array.isArray(r) &&
    Object.keys(r).length === fields.length && fields.every(k => Object.hasOwn(r, k)) &&
    r.schema === 'nexia.session-outcome/1' && typeof r.packageVersion === 'string' &&
    /^\d{1,5}(\.\d{1,5}){3}$/.test(r.packageVersion) && r.packageVersion.split('.').every(s => String(Number(s)) === s && Number(s) <= 65535) &&
    titles.has(r.title) && outcomes.has(r.outcome) && phases.has(r.phase) && architectures.has(r.architecture) &&
    reasons.has(r.reason) && matchesReason(r) && code(r.exitCode) && code(r.exceptionCode) && typeof r.missingApi === 'boolean';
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

const response = status => new Response(null, {status, headers: {'Cache-Control': 'no-store'}});
export const pruneSql = 'DELETE FROM reports WHERE received_at <= ?';
const insertSql = `INSERT INTO reports (received_at,package_version,title,outcome,phase,architecture,reason,exit_code,exception_code,missing_api)
  SELECT ?,?,?,?,?,?,?,?,?,? WHERE (SELECT count(*) FROM reports) < 2048`;

export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname;
    if (path !== '/v1/crashes' && path !== '/v1/expire') return response(404);
    if (request.method !== 'POST') return response(405);
    const now = Math.floor(Date.now() / 1000);
    try {
      // This route can only remove expired rows. A scheduled caller invokes it even when consoles are idle.
      if (path === '/v1/expire') {
        await env.DB.prepare(pruneSql).bind(now - retentionSeconds).run();
        return response(204);
      }
      if (request.headers.get('Content-Type')?.split(';')[0].trim().toLowerCase() !== 'application/json') return response(415);
      if (Number(request.headers.get('Content-Length')) > maxBodyBytes) return response(413);
      const r = await parseBody(request);
      if (!validReport(r)) return response(400);
      // Both statements execute in one D1 transaction. The cap holds across concurrent submissions.
      const [, inserted] = await env.DB.batch([
        env.DB.prepare(pruneSql).bind(now - retentionSeconds),
        env.DB.prepare(insertSql).bind(now, r.packageVersion, r.title, r.outcome, r.phase,
          r.architecture, r.reason, r.exitCode, r.exceptionCode, Number(r.missingApi))
      ]);
      return response(inserted.meta.changes === 1 ? 201 : 429);
    } catch { return response(503); }
  }
};
