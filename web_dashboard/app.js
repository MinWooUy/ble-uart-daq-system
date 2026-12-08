(() => {
  'use strict';
  const PREFIX = 'khtn/daq_giahuy';
  const TOPICS = { sensor: `${PREFIX}/sensor`, student: `${PREFIX}/student`, set: `${PREFIX}/config/set`, ack: `${PREFIX}/config/ack` };
  const $ = (id) => document.getElementById(id);
  const MAX_SAMPLES = 50;
  const students = new Map([
    ["23207064", { id: "23207064", name: "BuiGiaHuy", rssi: null, updatedAt: null }],
    ["23207077", { id: "23207077", name: "Lê Phan Thanh Liêm", rssi: null, updatedAt: null }],
    ["23207062", { id: "23207062", name: "Nguyễn Việt Hùng", rssi: null, updatedAt: null }]
  ]);
  const charts = [];
  let client = null;
  let nextReqId = 1;
  let pendingRequest = null;

  function setConnection(text, state = '') {
    $('connection-status').textContent = text;
    $('connection-dot').className = `dot ${state}`;
    $('apply-button').disabled = state !== 'on';
    $('connect-button').textContent = state === 'on' ? 'Ngắt kết nối' : 'Kết nối';
  }
  function setResult(text, state = '') {
    $('config-result').textContent = text;
    $('config-result').className = state;
  }
  function formatNumber(value, digits = 1) {
    return typeof value === 'number' && Number.isFinite(value) ? value.toFixed(digits) : '—';
  }
  function validNumber(value, min, max) {
    return typeof value === 'number' && Number.isFinite(value) && value >= min && value <= max;
  }
  function makeChart(canvasId, datasets, max = undefined) {
    if (typeof Chart === 'undefined') return null;
    return new Chart($(canvasId), {
      type: 'line',
      data: { labels: [], datasets: datasets.map(([label, color]) => ({ label, data: [], borderColor: color, backgroundColor: color, pointRadius: 0, borderWidth: 2, tension: 0.28, spanGaps: true })) },
      options: { responsive: true, maintainAspectRatio: false, animation: false, interaction: { mode: 'index', intersect: false }, plugins: { legend: { labels: { color: '#506284' } } }, scales: { x: { ticks: { color: '#687895', maxTicksLimit: 6 }, grid: { color: '#e4eaf5' } }, y: { min: 0, max, ticks: { color: '#687895' }, grid: { color: '#e4eaf5' } } } }
    });
  }
  function appendSample(chart, label, values) {
    if (!chart) return;
    chart.data.labels.push(label);
    values.forEach((value, i) => chart.data.datasets[i].data.push(value));
    if (chart.data.labels.length > MAX_SAMPLES) {
      chart.data.labels.shift();
      chart.data.datasets.forEach((dataset) => dataset.data.shift());
    }
    chart.update('none');
  }
  function renderSensor(data) {
    if (!validNumber(data.ntc_raw, 0, 4095) || !validNumber(data.ldr_raw, 0, 4095) || !validNumber(data.ntc_cal, -100, 200) || !validNumber(data.ldr_pct, 0, 100) || !validNumber(data.dht_temp, -100, 200) || !validNumber(data.dht_humi, 0, 100) || !Number.isInteger(data.alarm) || !validNumber(data.period_ms, 1, 60000)) return;
    $('ntc-cal').textContent = formatNumber(data.ntc_cal, 2);
    $('ntc-raw').textContent = data.ntc_raw;
    $('ldr-pct').textContent = formatNumber(data.ldr_pct, 1);
    $('ldr-raw').textContent = data.ldr_raw;
    $('dht-temp').textContent = formatNumber(data.dht_temp, 1);
    $('dht-humi').textContent = formatNumber(data.dht_humi, 1);
    $('period-value').textContent = data.period_ms;
    const now = new Date();
    $('last-update').textContent = `Cập nhật: ${now.toLocaleTimeString('vi-VN')}`;
    const alarms = [];
    if (data.alarm & 1) alarms.push('Nhiệt độ NTC vượt ngưỡng');
    if (data.alarm & 2) alarms.push('Lỗi đọc DHT11');
    $('alarm').textContent = alarms.length ? `Cảnh báo: ${alarms.join(' · ')}` : 'Hệ thống bình thường';
    $('alarm').className = `alarm ${alarms.length ? 'warning' : 'ok'}`;
    const label = now.toLocaleTimeString('vi-VN');
    appendSample(charts[0], label, [data.ntc_cal, data.dht_temp]);
    appendSample(charts[1], label, [data.ldr_pct]);
  }
  function renderStudents() {
    const body = $('student-body');
    body.replaceChildren();
    for (const item of [...students.values()].sort((a, b) => b.updatedAt - a.updatedAt)) {
      const row = document.createElement('tr');
      [item.id, item.name, item.updatedAt ? `${item.rssi} dBm` : '—', item.updatedAt ? new Date(item.updatedAt).toLocaleTimeString('vi-VN') : 'Chưa ghi nhận'].forEach((value) => {
        const td = document.createElement('td');
        td.textContent = value;
        row.append(td);
      });
      body.append(row);
    }
    $('export-students').disabled = students.size === 0;
  }
  function renderStudent(data) {
    if (typeof data.id !== 'string' || !data.id.trim() || typeof data.name !== 'string' || !data.name.trim() || !validNumber(data.rssi, -130, 0)) return;
    students.set(data.id.trim(), { id: data.id.trim(), name: data.name.trim(), rssi: data.rssi, updatedAt: Date.now() });
    renderStudents();
  }
  function handleAck(data) {
    if (!pendingRequest || data.req_id !== pendingRequest.reqId) return;
    clearTimeout(pendingRequest.timer);
    pendingRequest = null;
    const status = data.status;
    const detail = status === 'OK' ? `Đã áp dụng cấu hình${data.saved_flash ? ' và lưu Flash' : ''}.` : status === 'NACK' ? `STM32 từ chối cấu hình (mã lỗi ${data.err_code ?? '?'}).` : status === 'TIMEOUT' ? 'ESP32 không nhận được phản hồi từ STM32.' : 'Phản hồi không hợp lệ.';
    setResult(detail, status === 'OK' ? 'success' : 'error');
  }
  function handleMessage(topic, payload) {
    let data;
    try { data = JSON.parse(payload.toString()); } catch { return; }
    if (!data || typeof data !== 'object' || Array.isArray(data)) return;
    if (topic === TOPICS.sensor) renderSensor(data);
    else if (topic === TOPICS.student) renderStudent(data);
    else if (topic === TOPICS.ack) handleAck(data);
  }
  function disconnect() {
    if (client) { client.end(true); client = null; }
    if (pendingRequest) { clearTimeout(pendingRequest.timer); pendingRequest = null; }
    setConnection('Chưa kết nối');
    setResult('Kết nối MQTT để gửi cấu hình.');
  }
  function connect(url) {
    if (typeof mqtt === 'undefined') { setConnection('Không tải được mqtt.js', 'error'); return; }
    setConnection('Đang kết nối…', 'error');
    const active = mqtt.connect(url, { clientId: `daq_web_${Math.random().toString(16).slice(2)}`, clean: true, reconnectPeriod: 2000, connectTimeout: 10000 });
    client = active;
    active.on('connect', () => {
      active.subscribe([TOPICS.sensor, TOPICS.student, TOPICS.ack], { qos: 0 }, (err) => {
        if (active !== client) return;
        if (err) { setConnection('Lỗi đăng ký topic', 'error'); return; }
        setConnection('Đã kết nối', 'on');
        setResult('Sẵn sàng gửi cấu hình.');
      });
    });
    active.on('message', (topic, payload) => { if (active === client) handleMessage(topic, payload); });
    active.on('reconnect', () => { if (active === client) setConnection('Đang kết nối lại…', 'error'); });
    active.on('close', () => { if (active === client) setConnection('Mất kết nối', 'error'); });
    active.on('error', (err) => { if (active === client) setConnection(`Lỗi MQTT: ${err.message}`, 'error'); });
  }
  function exportStudents() {
    const csv = [['MSSV', 'Ho ten', 'RSSI (dBm)', 'Cap nhat'], ...[...students.values()].map((item) => [item.id, item.name, item.updatedAt ? item.rssi : '', item.updatedAt ? new Date(item.updatedAt).toLocaleString('vi-VN') : 'Chưa ghi nhận'])]
      .map((row) => row.map((cell) => `"${String(cell).replaceAll('"', '""')}"`).join(',')).join('\r\n');
    const blob = new Blob(['\ufeff', csv], { type: 'text/csv;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a'); a.href = url; a.download = 'ble_students.csv'; a.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }
  function sendConfig(event) {
    event.preventDefault();
    if (!client?.connected) { setResult('Chưa kết nối MQTT.', 'error'); return; }
    if (!$('config-form').reportValidity()) return;
    const fields = new FormData($('config-form'));
    const numeric = (key) => Number(fields.get(key));
    const reqId = nextReqId;
    nextReqId = nextReqId >= 255 ? 1 : nextReqId + 1;
    const config = { req_id: reqId, period_ms: numeric('period_ms'), ntc_gain: numeric('ntc_gain'), ntc_offset: numeric('ntc_offset'), ldr_gain: numeric('ldr_gain'), ldr_offset: numeric('ldr_offset'), ema_alpha: numeric('ema_alpha'), temp_thresh: numeric('temp_thresh'), save_flash: fields.has('save_flash') };
    if (pendingRequest) clearTimeout(pendingRequest.timer);
    setResult(`Đã gửi yêu cầu #${reqId}; đang chờ ESP32/STM32…`);
    pendingRequest = { reqId, timer: setTimeout(() => { if (pendingRequest?.reqId === reqId) { pendingRequest = null; setResult('Chưa nhận phản hồi cấu hình sau 5 giây.', 'error'); } }, 5000) };
    client.publish(TOPICS.set, JSON.stringify(config), { qos: 1, retain: false }, (err) => {
      if (err && pendingRequest?.reqId === reqId) { clearTimeout(pendingRequest.timer); pendingRequest = null; setResult(`Gửi thất bại: ${err.message}`, 'error'); }
    });
  }
  charts.push(makeChart('temperature-chart', [['NTC', '#2063c7'], ['DHT11', '#dc4e98']]));
  charts.push(makeChart('light-chart', [['LDR', '#8263d3']], 100));
  if (typeof Chart === 'undefined') setResult('Không tải được Chart.js; biểu đồ sẽ chưa hiển thị.', 'error');
  $('broker-form').addEventListener('submit', (event) => {
    event.preventDefault();
    if (client) { disconnect(); return; }
    const url = $('broker-url').value.trim();
    if (!/^wss?:\/\//i.test(url)) { setConnection('URL phải bắt đầu bằng ws:// hoặc wss://', 'error'); return; }
    connect(url);
  });
  $('config-form').addEventListener('submit', sendConfig);
  $('export-students').addEventListener('click', exportStudents);
  renderStudents();
  if (location.protocol === 'https:') $('broker-url').value = 'wss://broker.emqx.io:8084/mqtt';
})();
