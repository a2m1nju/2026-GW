const $ = (selector) => document.querySelector(selector);
const state = { world: { id: 'world-1', name: '네레이드 월드', villages: [] }, events: [], updated_at: null };
let selectedVillageId = null;
let selectedStageId = null;
let followActiveStage = true;
let socket = null;
let serverConnected = false;

const gameStateLabels = {
  title: '타이틀', prologue: '프롤로그', playing: '플레이 중', paused: '일시 정지',
  'log-viewer': '기록 열람', 'game-over': '게임 오버', 'final-choice': '최종 선택', ending: '엔딩'
};

function updateConnection() {
  const received = state.updated_at ? Date.parse(state.updated_at) : 0;
  const age = received ? Date.now() - received : Infinity;
  const gameSnapshot = state.world.id === 'depth-11000';
  const gameLive = serverConnected && gameSnapshot && age < 5000;
  $('#live-pill').classList.toggle('off', !gameLive);
  $('#live-label').textContent = gameLive ? 'GAME LIVE' : '대기';
  $('#connection-label').textContent = !serverConnected ? '서버 재연결 중…' : gameLive ? '게임 JSON 수신 중' : '서버 연결됨 · 게임 대기';
  $('#game-connection').textContent = !serverConnected ? '모니터 서버 연결이 끊겼습니다. 모니터링_실행.cmd를 실행하세요.' :
    gameLive ? `게임 연결됨 · ${gameStateLabels[state.world.game_state] || '실행 중'} · 마지막 수신 ${fmtTime(state.updated_at)}` :
    gameSnapshot ? '게임 데이터 수신이 멈췄습니다. 게임 실행 상태를 확인하세요.' :
    '서버 연결됨 · 게임을 실행하면 바다와 자원 정보가 표시됩니다.';
}

const labels = {
  healthy: '정상', active: '활동 중', idle: '대기', warning: '주의', danger: '위험',
  critical: '위험', offline: '오프라인', alert: '경계', roaming: '이동 중', unknown: '미확인'
};
const label = (status) => labels[status] || status || '미확인';
const safe = (value) => String(value ?? '').replace(/[&<>"']/g, (c) => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const statusClass = (status) => ['healthy','active','idle'].includes(status) ? 'healthy' :
  ['warning','danger','alert'].includes(status) ? 'warning' :
  ['critical','offline'].includes(status) ? 'critical' : 'neutral';
const count = (village, key) => Array.isArray(village[key]) ? village[key].length : Number(village[key === 'npcs' ? 'npc_count' : 'mob_count']) || 0;
const fmtTime = (time) => time ? new Date(time).toLocaleTimeString('ko-KR', { hour: '2-digit', minute: '2-digit', second: '2-digit' }) : '--:--:--';
const stageList = (world) => Array.isArray(world.stages) && world.stages.length ? world.stages :
  (world.villages?.length ? [{ id: 'sea-1', name: '기본 해역', status: world.status || 'unknown' }] : []);
const stageVillages = (villages, stageId, stages) => villages.filter((v) => (v.stage_id || stages[0]?.id) === stageId);
const stageCount = (stage, villages, key) => count(stage, key) + villages.reduce((sum, v) => sum + count(v, key), 0);

function render() {
  const allVillages = Array.isArray(state.world.villages) ? state.world.villages : [];
  const stages = stageList(state.world);
  if (!stages.some((s) => s.id === selectedStageId)) selectedStageId = null;
  if (followActiveStage && stages.some((s) => s.id === state.world.active_stage_id)) selectedStageId = state.world.active_stage_id;
  if (!selectedStageId) selectedStageId = stages[0]?.id || null;
  const stage = stages.find((s) => s.id === selectedStageId);
  const villages = stageVillages(allVillages, selectedStageId, stages);
  if (!villages.some((v) => v.id === selectedVillageId)) selectedVillageId = villages[0]?.id || null;
  const totalNpcs = allVillages.reduce((sum, v) => sum + count(v, 'npcs'), 0) + stages.reduce((sum, s) => sum + count(s, 'npcs'), 0);
  const totalMobs = allVillages.reduce((sum, v) => sum + count(v, 'mobs'), 0) + stages.reduce((sum, s) => sum + count(s, 'mobs'), 0);
  const activeNpcs = [...allVillages, ...stages].reduce((sum, area) => sum + (Array.isArray(area.npcs) ? area.npcs.filter((npc) => npc.status === 'active').length : 0), 0);
  const alertCount = [...allVillages, ...stages].filter((v) => ['warning', 'danger', 'critical'].includes(v.status)).length;
  const areas = [...allVillages, ...stages];
  const worldStatus = areas.some((v) => ['critical', 'danger'].includes(v.status)) ? 'critical' :
    areas.some((v) => v.status === 'warning') ? 'warning' : areas.length ? (state.world.status || 'healthy') : 'unknown';

  $('#world-title').innerHTML = `${safe(state.world.name || '이름 없는 월드')} <span class="heading-star">✦</span>`;
  $('#village-count').textContent = allVillages.length;
  $('#npc-count').textContent = totalNpcs;
  $('#mob-count').textContent = totalMobs;
  $('#alert-count').textContent = alertCount;
  $('#npc-active').textContent = `활동 중 ${activeNpcs}명`;
  $('#village-panel-count').textContent = `${villages.length} VILLAGES`;
  $('#world-status').className = `badge ${statusClass(worldStatus)}`;
  $('#world-status').textContent = label(worldStatus);
  $('#updated-at').textContent = state.updated_at ? `마지막 수신 ${fmtTime(state.updated_at)}` : '마지막 수신 없음';

  renderStages(stages, allVillages);
  renderPlayer();
  renderMap(villages, stage);
  renderVillageList(villages);
  renderDetail(villages, stage);
  renderEvents();
  updateConnection();
}

function renderPlayer() {
  const player = state.world.player;
  const panel = $('#player-telemetry');
  panel.hidden = !player;
  if (!player) return;
  panel.innerHTML = `<span>ORPHEUS / LIVE</span><span>OXYGEN <strong>${safe(player.oxygen ?? '—')}%</strong></span><span>POWER <strong>${safe(player.power ?? '—')}%</strong></span><span>HULL <strong>${safe(player.hull ?? '—')}%</strong></span><span>LOGS <strong>${safe(player.collected_logs ?? '—')}/3</strong></span>`;
}

function renderStages(stages, allVillages) {
  $('#stage-progress').textContent = `${stages.length} SEAS`;
  $('#stage-strip').innerHTML = stages.length ? stages.map((stage, index) => {
    const villages = stageVillages(allVillages, stage.id, stages);
    const active = stage.id === state.world.active_stage_id;
    return `<button class="stage-card ${stage.id === selectedStageId ? 'selected' : ''}" type="button" data-stage="${safe(stage.id)}"><span class="stage-number">0${index+1}</span><span class="stage-copy"><strong>${safe(stage.name || stage.id)}</strong><small>${safe(stage.description || (index === 0 ? '시작 해역' : '다음 해역'))}</small></span><span class="stage-meta">NPC <b>${stageCount(stage,villages,'npcs')}</b><br>MOB <b>${stageCount(stage,villages,'mobs')}</b></span><span class="stage-live ${active ? '' : 'off'}">${active ? '현재' : label(stage.status)}</span></button>`;
  }).join('') : '<div class="stage-empty">수신된 바다 스테이지가 없습니다.</div>';
}

function renderMap(villages, stage) {
  $('#map-empty').hidden = villages.length > 0 || !!stage;
  const nodes = villages.length ? villages : stage ? [{ ...stage, x: 44, y: 50, stageOnly: true }] : [];
  const points = nodes.map((v, index) => ({
    x: Math.max(10, Math.min(85, Number(v.x) || 19 + index * 29)),
    y: Math.max(17, Math.min(82, Number(v.y) || 30 + index * 18))
  }));
  $('#map-nodes').innerHTML = nodes.map((v, i) => `<button class="map-node ${statusClass(v.status)} ${v.id === selectedVillageId ? 'selected' : ''}" type="button" ${v.stageOnly ? 'disabled' : `data-village="${safe(v.id)}"`} style="left:${points[i].x}%;top:${points[i].y}%"><span class="node-circle"></span><span><span class="node-name">${safe(v.name || v.id)}</span><span class="node-meta">NPC ${count(v,'npcs')} · MOB ${count(v,'mobs')}</span></span></button>`).join('');
  const svg = $('#map-lines');
  svg.replaceChildren();
  svg.setAttribute('viewBox', '0 0 100 100');
  svg.setAttribute('preserveAspectRatio', 'none');
  for (let i = 1; i < points.length; i++) {
    const line = document.createElementNS('http://www.w3.org/2000/svg', 'line');
    line.setAttribute('x1', points[i-1].x);
    line.setAttribute('y1', points[i-1].y);
    line.setAttribute('x2', points[i].x);
    line.setAttribute('y2', points[i].y);
    line.setAttribute('stroke', '#65c7b65c');
    line.setAttribute('stroke-width', '.35');
    line.setAttribute('stroke-dasharray', '1 1');
    svg.append(line);
  }
}

function renderVillageList(villages) {
  $('#village-list').innerHTML = villages.length ? villages.map((v) => `<button class="village-row ${v.id === selectedVillageId ? 'selected' : ''}" type="button" data-village="${safe(v.id)}"><span class="village-symbol">⌘</span><span class="village-main"><strong>${safe(v.name || v.id)}</strong><small>${safe(v.region || '지역 정보 없음')} · ${safe(label(v.status))}</small></span><span class="village-numbers">NPC <b>${count(v,'npcs')}</b><br>MOB <b>${count(v,'mobs')}</b></span><span class="village-indicator ${statusClass(v.status)}"></span></button>`).join('') : `<div class="empty-list">${state.world.id === 'depth-11000' ? '현재 게임에는 마을과 NPC가 아직 없습니다.<br>바다별 관제에서 해역과 몬스터 상태를 확인하세요.' : '등록된 마을이 없습니다.'}</div>`;
  const select = $('#village-select');
  select.innerHTML = villages.map((v) => `<option value="${safe(v.id)}">${safe(v.name || v.id)}</option>`).join('');
  if (selectedVillageId) select.value = selectedVillageId;
  select.disabled = !villages.length;
}

function renderDetail(villages, stage) {
  const village = villages.find((v) => v.id === selectedVillageId);
  const area = village || stage;
  $('#detail-title').textContent = area ? `${area.name || area.id} · NPC 상태` : 'NPC 상태';
  const term = $('#npc-search').value.trim().toLocaleLowerCase();
  const npcs = Array.isArray(area?.npcs) ? area.npcs.filter((npc) => `${npc.name || ''} ${npc.role || ''}`.toLocaleLowerCase().includes(term)) : [];
  $('#npc-table').innerHTML = npcs.length ? npcs.map((npc) => {
    const hp = Math.max(0, Math.min(100, Number(npc.hp) || 0));
    return `<tr><td><strong>${safe(npc.name || npc.id)}</strong><small>${safe(npc.role || '역할 미지정')}</small></td><td>${safe(npc.location || '위치 미확인')}</td><td><span class="status-text ${statusClass(npc.status)}">${safe(label(npc.status))}</span></td><td><span class="hp-track"><span class="hp-fill ${hp < 40 ? 'low' : ''}" style="width:${hp}%"></span></span>${npc.hp == null ? '—' : hp + '%'}</td></tr>`;
  }).join('') : '<tr><td class="table-empty" colspan="4">표시할 NPC가 없습니다.</td></tr>';
  const mobs = Array.isArray(area?.mobs) ? area.mobs : [];
  const groups = mobs.reduce((acc, mob) => { const name = mob.name || mob.id || '미분류'; acc[name] = (acc[name] || 0) + 1; return acc; }, {});
  $('#mob-strip').innerHTML = `<span>MONSTERS · ${count(area || {},'mobs')}</span>` + (Object.entries(groups).map(([name, amount]) => `<span class="mob-chip">${safe(name)}<b>${amount}</b></span>`).join('') || '<span class="mob-chip">개체 정보 없음</span>');
}

function renderEvents() {
  $('#events-list').innerHTML = state.events.length ? state.events.slice(0, 7).map((event) => `<div class="event-row"><span class="event-icon">⌁</span><span class="event-copy"><strong>${safe(event.message)}</strong><small>${safe(event.village)} · ${safe(event.type)}</small></span><span class="event-time">${fmtTime(event.time)}</span></div>`).join('') : '<div class="empty-list">아직 수신한 메시지가 없습니다.</div>';
}

async function sendMessage(message) {
  const response = await fetch('/api/messages', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(message) });
  const result = await response.json();
  if (!response.ok) throw new Error(result.error || '전송 실패');
  return result;
}

document.addEventListener('click', (event) => {
  const stage = event.target.closest('[data-stage]');
  if (stage) { selectedStageId = stage.dataset.stage; selectedVillageId = null; followActiveStage = false; render(); return; }
  const target = event.target.closest('[data-village]');
  if (target) { selectedVillageId = target.dataset.village; render(); }
});
$('#village-select').addEventListener('change', (event) => { selectedVillageId = event.target.value; render(); });
$('#npc-search').addEventListener('input', () => renderDetail(stageVillages(state.world.villages || [], selectedStageId, stageList(state.world)), stageList(state.world).find((s) => s.id === selectedStageId)));
$('#endpoint-url').textContent = `${location.origin}/api/messages`;
$('#copy-endpoint').addEventListener('click', async () => {
  try { await navigator.clipboard.writeText(`${location.origin}/api/messages`); $('#copy-endpoint').textContent = '복사됨'; }
  catch { $('#copy-endpoint').textContent = '복사 실패'; }
  setTimeout(() => { $('#copy-endpoint').textContent = '복사'; }, 1800);
});
$('#demo-button').addEventListener('click', async () => {
  try {
    const sample = await (await fetch('/sample-message.json')).json();
    await sendMessage(sample);
    $('#send-result').className = '';
    $('#send-result').textContent = '예시 데이터 적용됨';
  } catch (error) { $('#send-result').className = 'error'; $('#send-result').textContent = error.message; }
});
$('#send-button').addEventListener('click', async () => {
  const result = $('#send-result');
  try {
    await sendMessage(JSON.parse($('#json-input').value));
    result.className = '';
    result.textContent = '메시지 수신 완료';
  } catch (error) { result.className = 'error'; result.textContent = error.message; }
});
$('#socket-button').addEventListener('click', () => {
  if (socket) { socket.close(); socket = null; $('#socket-button').textContent = '연결'; $('#socket-status').textContent = '연결 해제됨'; return; }
  const url = $('#socket-url').value.trim();
  if (!/^wss?:\/\//.test(url)) { $('#socket-status').textContent = 'ws:// 또는 wss:// 주소를 입력하세요.'; return; }
  socket = new WebSocket(url);
  $('#socket-status').textContent = '연결 중…';
  socket.onopen = () => { $('#socket-button').textContent = '해제'; $('#socket-status').textContent = 'WebSocket 연결됨 · JSON 수신 중'; };
  socket.onmessage = async (event) => {
    try { await sendMessage(JSON.parse(event.data)); $('#socket-status').textContent = `마지막 수신 ${new Date().toLocaleTimeString('ko-KR')}`; }
    catch (error) { $('#socket-status').textContent = `수신 오류: ${error.message}`; }
  };
  socket.onerror = () => { $('#socket-status').textContent = 'WebSocket 연결 오류'; };
  socket.onclose = () => { socket = null; $('#socket-button').textContent = '연결'; };
});

function connectLive() {
  const events = new EventSource('/api/events');
  events.onopen = () => { serverConnected = true; updateConnection(); };
  events.onmessage = (event) => { Object.assign(state, JSON.parse(event.data)); render(); };
  events.onerror = () => { serverConnected = false; updateConnection(); };
}
$('#clock').textContent = new Date().toLocaleString('ko-KR', { month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' });
setInterval(() => { $('#clock').textContent = new Date().toLocaleString('ko-KR', { month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' }); }, 60000);
setInterval(updateConnection, 1000);
render();
connectLive();
