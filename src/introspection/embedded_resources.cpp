#include "introspection/embedded_resources.h"

namespace neuromem {

std::string getEmbeddedDashboardHtml() {
    return R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>NeuroMem-AI Runtime Dashboard</title>
<link rel="stylesheet" href="/static/dashboard.css">
</head>
<body>
<div id="app">
  <header class="header">
    <div class="header-left">
      <h1 class="logo"><span class="logo-icon">&#x1F9E0;</span> NeuroMem-AI <span class="logo-sub">Runtime Dashboard</span></h1>
    </div>
    <div class="header-center">
      <div class="tab-bar">
        <button class="tab-btn tab-btn-active" data-tab="introspection">&#x1F4CA; 运行监控</button>
        <button class="tab-btn" data-tab="benchmark">&#x1F4CA; 基准测试</button>
      </div>
    </div>
    <div class="header-right">
      <button class="sim-btn" id="sim-process-btn" title="Simulate ProcessContext">&#x26A1; Simulate</button>
      <button class="sim-btn sim-btn-alt" id="sim-retrieve-btn" title="Simulate RetrieveMemory">&#x1F50D; Retrieve</button>
      <span id="live-indicator" class="live-dot"></span>
      <span id="live-text">Live</span>
      <label class="toggle-label">
        Tracing:
        <input type="checkbox" id="tracing-toggle" checked>
        <span class="toggle-slider"></span>
      </label>
    </div>
  </header>

  <section class="panel" id="overview-panel">
    <h2 class="panel-title">&#x1F4CA; 系统总览</h2>
    <div class="stats-grid">
      <div class="stat-card">
        <div class="stat-value" id="stat-total-requests">0</div>
        <div class="stat-label">请求总数</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-active-requests">0</div>
        <div class="stat-label">活跃请求</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-avg-latency">0ms</div>
        <div class="stat-label">平均延迟</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-p99-latency">0ms</div>
        <div class="stat-label">P99延迟</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-emu-count">0</div>
        <div class="stat-label">EMU</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-smk-count">0</div>
        <div class="stat-label">SMK</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-skill-count">0</div>
        <div class="stat-label">Skill</div>
      </div>
      <div class="stat-card">
        <div class="stat-value" id="stat-ram-usage">0/95MB</div>
        <div class="stat-label">RAM</div>
      </div>
    </div>
  </section>

  <section class="panel" id="topology-panel">
    <h2 class="panel-title">&#x1F30A; 模块数据流拓扑 <span class="anim-status" id="anim-status"></span></h2>
    <div class="topology-container">
      <canvas id="topology-canvas" width="1200" height="800"></canvas>
    </div>
    <div class="topology-legend" id="topology-legend"></div>
  </section>

  <section class="panel" id="traces-panel">
    <h2 class="panel-title">&#x1F4DD; 最近请求列表</h2>
    <table class="trace-table">
      <thead>
        <tr>
          <th>#</th>
          <th>TraceID</th>
          <th>Type</th>
          <th>Latency</th>
          <th>Confidence</th>
          <th>Path</th>
          <th>Status</th>
        </tr>
      </thead>
      <tbody id="trace-table-body">
        <tr><td colspan="7" class="empty-row">暂无请求数据 — 点击上方 Simulate 按钮生成数据</td></tr>
      </tbody>
    </table>
  </section>

  <section class="panel hidden" id="detail-panel">
    <h2 class="panel-title">请求详情 <button class="close-btn" id="close-detail">&times;</button></h2>
    <div class="detail-header" id="detail-header"></div>
    <div class="waterfall-container">
      <h3>Waterfall 瀑布图</h3>
      <div id="waterfall-chart"></div>
    </div>
    <div class="span-detail-container hidden" id="span-detail-container">
      <h3>Span 详情</h3>
      <div id="span-detail-content"></div>
    </div>
  </section>

  <section class="panel" id="metrics-panel">
    <h2 class="panel-title">&#x1F4C8; 性能监控</h2>
    <div class="metrics-grid">
      <div class="metric-chart">
        <h3>延迟趋势 (最近请求)</h3>
        <canvas id="latency-chart" width="400" height="200"></canvas>
      </div>
      <div class="metric-chart">
        <h3>模块耗时占比</h3>
        <div id="module-breakdown"></div>
      </div>
    </div>
  </section>

  <section class="panel" id="memory-panel">
    <h2 class="panel-title">&#x1F9E0; 记忆状态</h2>
    <div class="memory-grid">
      <div class="memory-card">
        <h3>EMU 统计</h3>
        <div id="emu-stats"></div>
      </div>
      <div class="memory-card">
        <h3>SMK 统计</h3>
        <div id="smk-stats"></div>
      </div>
      <div class="memory-card">
        <h3>Skill 统计</h3>
        <div id="skill-stats"></div>
      </div>
    </div>
  </section>
</div>
<div id="benchmark-panel" class="benchmark-panel hidden">
  <iframe id="benchmark-iframe" src="http://localhost:8000/" frameborder="0" allowfullscreen></iframe>
  <div id="benchmark-placeholder">
    <div class="placeholder-content">
      <h2>&#x1F4CA; 基准测试 Dashboard</h2>
      <p>请确保 Benchmark Dashboard 服务运行在 <code>http://localhost:8000</code></p>
      <p>启动命令：<code>cd benchmarks && python dashboard_server.py</code></p>
      <button class="retry-btn" onclick="window.retryBenchmark()">&#x1F504; 重新连接</button>
    </div>
  </div>
</div>
<script src="/static/dashboard.js"></script>
</body>
</html>)HTML";
}

std::string getEmbeddedDashboardCss() {
    return R"CSS(
:root {
  --bg-primary: #0a0e1a;
  --bg-secondary: #111827;
  --bg-card: #1f2937;
  --bg-card-hover: #374151;
  --text-primary: #f1f5f9;
  --text-secondary: #94a3b8;
  --text-muted: #64748b;
  --accent-blue: #3b82f6;
  --accent-green: #10b981;
  --accent-amber: #f59e0b;
  --accent-purple: #8b5cf6;
  --accent-red: #ef4444;
  --accent-orange: #f97316;
  --accent-dark-blue: #1e40af;
  --border-color: #374151;
  --success: #22c55e;
  --error: #ef4444;
  --warning: #f59e0b;
  --glow-blue: 0 0 20px rgba(59,130,246,0.5), 0 0 40px rgba(59,130,246,0.2);
  --glow-green: 0 0 20px rgba(16,185,129,0.5), 0 0 40px rgba(16,185,129,0.2);
  --glow-purple: 0 0 20px rgba(139,92,246,0.5), 0 0 40px rgba(139,92,246,0.2);
  --glow-red: 0 0 20px rgba(239,68,68,0.5), 0 0 40px rgba(239,68,68,0.2);
  --glow-amber: 0 0 20px rgba(245,158,11,0.5), 0 0 40px rgba(245,158,11,0.2);
  --glow-orange: 0 0 20px rgba(249,115,22,0.5), 0 0 40px rgba(249,115,22,0.2);
}

* { margin: 0; padding: 0; box-sizing: border-box; }

body {
  font-family: 'SF Mono', 'Fira Code', 'Cascadia Code', 'JetBrains Mono', monospace;
  background: var(--bg-primary);
  background-image:
    radial-gradient(ellipse at 20% 50%, rgba(59,130,246,0.03) 0%, transparent 50%),
    radial-gradient(ellipse at 80% 20%, rgba(139,92,246,0.03) 0%, transparent 50%),
    radial-gradient(ellipse at 50% 80%, rgba(16,185,129,0.02) 0%, transparent 50%);
  color: var(--text-primary);
  line-height: 1.6;
  min-height: 100vh;
}

.header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  padding: 10px 24px;
  background: rgba(17,24,39,0.95);
  backdrop-filter: blur(12px);
  border-bottom: 1px solid var(--border-color);
  position: sticky;
  top: 0;
  z-index: 100;
}

.logo { font-size: 18px; font-weight: 700; color: var(--accent-blue); }
.logo-icon { font-size: 20px; margin-right: 4px; }
.logo-sub { font-size: 13px; font-weight: 400; color: var(--text-secondary); }

.header-right { display: flex; align-items: center; gap: 12px; }
.header-center { flex: 1; display: flex; justify-content: center; }

.tab-bar { display: flex; gap: 4px; background: var(--bg-card); border-radius: 8px; padding: 4px; }
.tab-btn {
  padding: 6px 16px;
  border-radius: 6px;
  border: none;
  background: transparent;
  color: var(--text-secondary);
  font-size: 12px;
  font-weight: 500;
  cursor: pointer;
  transition: all 0.2s ease;
  font-family: inherit;
}
.tab-btn:hover { color: var(--text-primary); background: rgba(255,255,255,0.05); }
.tab-btn-active {
  background: var(--accent-blue);
  color: white;
  box-shadow: 0 0 12px rgba(59,130,246,0.4);
}

.benchmark-panel {
  position: fixed;
  top: 0; left: 0; right: 0; bottom: 0;
  background: var(--bg-primary);
  z-index: 200;
  display: flex;
  flex-direction: column;
}
.benchmark-panel.hidden { display: none; }

#benchmark-iframe {
  flex: 1;
  width: 100%;
  height: 100%;
  border: none;
}

#benchmark-placeholder {
  position: absolute;
  top: 50%; left: 50%;
  transform: translate(-50%, -50%);
  text-align: center;
  color: var(--text-secondary);
}
.placeholder-content h2 {
  font-size: 24px;
  color: var(--text-primary);
  margin-bottom: 16px;
}
.placeholder-content p {
  margin: 8px 0;
  font-size: 14px;
}
.placeholder-content code {
  background: var(--bg-card);
  padding: 4px 8px;
  border-radius: 4px;
  font-family: monospace;
  font-size: 13px;
  color: var(--accent-blue);
}
.retry-btn {
  margin-top: 20px;
  padding: 10px 24px;
  border-radius: 8px;
  border: 1px solid var(--accent-blue);
  background: rgba(59,130,246,0.15);
  color: var(--accent-blue);
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.2s ease;
  font-family: inherit;
}
.retry-btn:hover {
  background: rgba(59,130,246,0.3);
  box-shadow: 0 0 16px rgba(59,130,246,0.4);
}

.sim-btn {
  padding: 5px 14px;
  border-radius: 6px;
  border: 1px solid var(--accent-blue);
  background: rgba(59,130,246,0.15);
  color: var(--accent-blue);
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.25s ease;
  font-family: inherit;
}
.sim-btn:hover {
  background: rgba(59,130,246,0.3);
  box-shadow: var(--glow-blue);
  transform: translateY(-1px);
}
.sim-btn:active { transform: translateY(0); }
.sim-btn-alt {
  border-color: var(--accent-purple);
  background: rgba(139,92,246,0.15);
  color: var(--accent-purple);
}
.sim-btn-alt:hover {
  background: rgba(139,92,246,0.3);
  box-shadow: var(--glow-purple);
}

.live-dot {
  width: 8px; height: 8px; border-radius: 50%;
  background: var(--success);
  box-shadow: 0 0 8px rgba(34,197,94,0.6);
  animation: livePulse 2s ease-in-out infinite;
  display: inline-block;
}

@keyframes livePulse {
  0%, 100% { opacity: 1; box-shadow: 0 0 8px rgba(34,197,94,0.6); }
  50% { opacity: 0.4; box-shadow: 0 0 4px rgba(34,197,94,0.3); }
}

.toggle-label {
  display: flex; align-items: center; gap: 8px;
  font-size: 12px; color: var(--text-secondary); cursor: pointer;
}

.toggle-slider {
  width: 36px; height: 20px; background: var(--bg-card);
  border-radius: 10px; position: relative; transition: background 0.3s;
  display: inline-block;
}

.toggle-slider::after {
  content: ''; width: 16px; height: 16px; border-radius: 50%;
  background: var(--text-secondary); position: absolute;
  top: 2px; left: 2px; transition: transform 0.3s;
}

input[type="checkbox"]:checked + .toggle-slider {
  background: var(--accent-green);
}

input[type="checkbox"]:checked + .toggle-slider::after {
  transform: translateX(16px); background: white;
}

input[type="checkbox"] { display: none; }

.panel {
  margin: 12px 20px;
  background: rgba(17,24,39,0.8);
  backdrop-filter: blur(8px);
  border-radius: 12px;
  border: 1px solid var(--border-color);
  padding: 16px 20px;
  transition: border-color 0.3s;
}

.panel:hover { border-color: rgba(59,130,246,0.3); }
.panel.hidden { display: none; }

.panel-title {
  font-size: 14px; font-weight: 600;
  color: var(--text-primary);
  margin-bottom: 12px;
  display: flex; justify-content: space-between; align-items: center;
}

.anim-status {
  font-size: 11px;
  color: var(--accent-amber);
  font-weight: 400;
  opacity: 0;
  transition: opacity 0.3s;
}
.anim-status.active {
  opacity: 1;
  animation: statusBlink 0.8s ease-in-out infinite;
}
@keyframes statusBlink {
  0%, 100% { opacity: 1; }
  50% { opacity: 0.5; }
}

.close-btn {
  background: none; border: none; color: var(--text-secondary);
  font-size: 20px; cursor: pointer; padding: 0 4px;
}
.close-btn:hover { color: var(--text-primary); }

.stats-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(120px, 1fr));
  gap: 12px;
}

.stat-card {
  background: var(--bg-card);
  border-radius: 8px;
  padding: 14px;
  text-align: center;
  border: 1px solid transparent;
  transition: all 0.3s ease;
}
.stat-card:hover {
  border-color: rgba(59,130,246,0.3);
  background: var(--bg-card-hover);
}

.stat-value {
  font-size: 24px; font-weight: 700;
  color: var(--accent-blue);
  font-variant-numeric: tabular-nums;
  transition: color 0.3s;
}

.stat-value.updated {
  color: var(--accent-amber);
  text-shadow: 0 0 12px rgba(245,158,11,0.5);
}

.stat-label {
  font-size: 10px; color: var(--text-muted);
  text-transform: uppercase; margin-top: 4px;
  letter-spacing: 0.5px;
}

.topology-container {
  overflow-x: auto;
  display: flex;
  justify-content: center;
  background: radial-gradient(ellipse at center, rgba(59,130,246,0.04) 0%, transparent 70%);
  border-radius: 8px;
  padding: 8px;
}

#topology-canvas {
  width: 100%;
  height: auto;
  aspect-ratio: 1200 / 800;
  border-radius: 8px;
}

.topology-legend {
  display: flex;
  justify-content: center;
  gap: 16px;
  margin-top: 10px;
  flex-wrap: wrap;
}

.legend-item {
  display: flex;
  align-items: center;
  gap: 6px;
  font-size: 11px;
  color: var(--text-muted);
}

.legend-dot {
  width: 10px;
  height: 10px;
  border-radius: 50%;
  display: inline-block;
}

.trace-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 13px;
}

.trace-table th {
  text-align: left;
  padding: 8px 12px;
  color: var(--text-muted);
  font-weight: 500;
  border-bottom: 1px solid var(--border-color);
  font-size: 11px;
  text-transform: uppercase;
}

.trace-table td {
  padding: 8px 12px;
  border-bottom: 1px solid rgba(71, 85, 105, 0.3);
  font-variant-numeric: tabular-nums;
}

.trace-table tbody tr {
  cursor: pointer;
  transition: background 0.15s;
}

.trace-table tbody tr:hover {
  background: var(--bg-card);
}

.empty-row {
  text-align: center;
  color: var(--text-muted);
  padding: 24px !important;
}

.trace-id { font-family: monospace; font-size: 12px; color: var(--accent-purple); }
.trace-type { color: var(--accent-blue); }
.trace-latency { color: var(--accent-amber); }
.trace-confidence { color: var(--accent-green); }
.trace-path { color: var(--text-secondary); font-size: 12px; }

.status-ok { color: var(--success); }
.status-error { color: var(--error); }
.status-rejected { color: var(--warning); }

.detail-header {
  background: var(--bg-card);
  border-radius: 6px;
  padding: 12px 16px;
  margin-bottom: 16px;
  font-size: 13px;
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(200px, 1fr));
  gap: 8px;
}

.detail-field { display: flex; gap: 8px; }
.detail-label { color: var(--text-muted); }
.detail-value { color: var(--text-primary); font-weight: 500; }

.waterfall-container {
  margin-bottom: 16px;
  overflow-x: auto;
  overflow-y: visible;
}
.waterfall-container h3 { font-size: 13px; color: var(--text-secondary); margin-bottom: 8px; }

.waterfall-bar-row {
  display: flex; align-items: center; gap: 8px;
  padding: 3px 0; cursor: pointer;
  transition: background 0.15s;
  border-radius: 3px;
  min-width: 0;
}
.waterfall-bar-row:hover { background: var(--bg-card); }

.waterfall-label {
  width: 140px; font-size: 12px; color: var(--text-secondary);
  text-align: right; flex-shrink: 0; font-family: monospace;
}

.waterfall-bar-container {
  flex: 1; height: 18px; position: relative;
  overflow: hidden;
  min-width: 0;
}

.waterfall-bar {
  height: 100%; border-radius: 3px;
  position: absolute; top: 0;
  min-width: 2px;
  max-width: 100%;
  transition: opacity 0.2s;
}

.waterfall-bar:hover { opacity: 0.8; }

.waterfall-time {
  width: 60px; font-size: 11px; color: var(--text-muted);
  text-align: right; flex-shrink: 0; font-family: monospace;
}

.parallel-indicator {
  font-size: 10px; color: var(--accent-purple);
  margin-left: 4px;
}

.span-detail-container h3 { font-size: 13px; color: var(--text-secondary); margin-bottom: 8px; }

#span-detail-content {
  background: var(--bg-card);
  border-radius: 6px;
  padding: 12px 16px;
  font-size: 13px;
}

.attr-row { display: flex; gap: 8px; padding: 2px 0; }
.attr-key { color: var(--accent-purple); font-family: monospace; min-width: 160px; }
.attr-value { color: var(--text-primary); font-family: monospace; }

.metrics-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 16px;
}

.metric-chart h3 { font-size: 13px; color: var(--text-secondary); margin-bottom: 8px; }

#module-breakdown {
  font-size: 13px;
}

.breakdown-row {
  display: flex; align-items: center; gap: 8px;
  padding: 4px 0;
}

.breakdown-bar-bg {
  flex: 1; height: 16px; background: var(--bg-card);
  border-radius: 3px; overflow: hidden;
}

.breakdown-bar {
  height: 100%; border-radius: 3px;
  transition: width 0.5s ease;
}

.breakdown-label {
  width: 120px; font-size: 12px; color: var(--text-secondary);
  font-family: monospace;
}

.breakdown-value {
  width: 60px; font-size: 12px; color: var(--text-muted);
  text-align: right; font-family: monospace;
}

.memory-grid {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 16px;
}

.memory-card {
  background: var(--bg-card);
  border-radius: 6px;
  padding: 12px 16px;
}

.memory-card h3 {
  font-size: 13px; color: var(--text-secondary);
  margin-bottom: 8px;
}

.memory-stat-row {
  display: flex; justify-content: space-between;
  padding: 3px 0; font-size: 13px;
}

.memory-stat-label { color: var(--text-muted); }
.memory-stat-value { color: var(--text-primary); font-weight: 500; font-variant-numeric: tabular-nums; }

@media (max-width: 768px) {
  .stats-grid { grid-template-columns: repeat(4, 1fr); }
  .metrics-grid { grid-template-columns: 1fr; }
  .memory-grid { grid-template-columns: 1fr; }
  .header { flex-direction: column; gap: 8px; }
}
)CSS";
}

std::string getEmbeddedDashboardJs() {
    return R"JS(
(function() {
'use strict';

// ============================================================
// State
// ============================================================
let recentTraces = [];
let topologyData = null;
let latencyHistory = [];
const MAX_LATENCY_HISTORY = 100;

// Layer colors
const LAYER_COLORS = {
  perception: '#3b82f6',
  working: '#10b981',
  ltm_lifecycle: '#f59e0b',
  ltm_retrieval: '#8b5cf6',
  ltm_forgetting: '#6b7280',
  meta_memory: '#ef4444',
  ltm_profile: '#f97316',
  security: '#1e40af',
  infra: '#9ca3af'
};

// ============================================================
// Animation Engine — Particle Flow System
// ============================================================
let animationFrameId = null;
let particles = [];
let activeNodes = {};
let glowEdges = {};
let animationStartTime = 0;
let animationDuration = 0;
let isAnimating = false;

const NODE_WIDTH = 120;
const NODE_HEIGHT = 36;
const PARTICLE_SIZE = 5;
const PARTICLE_TRAIL_LENGTH = 12;

// Extended node positions for all 20 modules
const nodePositions = {
  uco_validator:          { x: 60,   y: 55 },
  noise_pruner:           { x: 240,  y: 55 },
  attention_gate:         { x: 420,  y: 55 },
  snapshot_manager:       { x: 600,  y: 55 },
  multi_scale_summarizer: { x: 200,  y: 155 },
  central_executive:      { x: 480,  y: 155 },
  emu_generator:          { x: 60,   y: 275 },
  preference_manager:     { x: 60,   y: 375 },
  habit_profiler:         { x: 200,  y: 375 },
  relationship_graph:     { x: 200,  y: 455 },
  preference_injector:    { x: 60,   y: 455 },
  fingerprint_matcher:    { x: 420,  y: 275 },
  keyword_searcher:       { x: 600,  y: 275 },
  vector_searcher:        { x: 780,  y: 275 },
  fusion_ranker:          { x: 600,  y: 375 },
  context_compressor:     { x: 600,  y: 455 },
  evidence_checker:       { x: 420,  y: 565 },
  trust_weighter:         { x: 600,  y: 565 },
  confidence_estimator:   { x: 780,  y: 565 },
  audit_logger:           { x: 600,  y: 675 }
};

// Layer background definitions
const layerBands = [
  { y: 25,  h: 80,  color: 'rgba(59,130,246,0.06)',  border: 'rgba(59,130,246,0.15)',  label: '感知层 Perception',     labelColor: '#3b82f6' },
  { y: 125, h: 80,  color: 'rgba(16,185,129,0.06)',  border: 'rgba(16,185,129,0.15)',  label: '工作层 Working Memory',  labelColor: '#10b981' },
  { y: 245, h: 120, color: 'rgba(245,158,11,0.04)',  border: 'rgba(245,158,11,0.12)',  label: '生命周期引擎 Lifecycle',  labelColor: '#f59e0b' },
  { y: 245, h: 120, color: 'rgba(139,92,246,0.04)',  border: 'rgba(139,92,246,0.12)',  label: 'CAR检索引擎 Retrieval',   labelColor: '#8b5cf6', labelX: 400 },
  { y: 345, h: 160, color: 'rgba(249,115,22,0.04)',  border: 'rgba(249,115,22,0.12)',  label: '用户画像 Profile',        labelColor: '#f97316' },
  { y: 345, h: 160, color: 'rgba(139,92,246,0.03)',  border: 'rgba(139,92,246,0.10)',  label: '融合排序 Fusion',          labelColor: '#8b5cf6', labelX: 400 },
  { y: 535, h: 80,  color: 'rgba(239,68,68,0.05)',   border: 'rgba(239,68,68,0.12)',   label: '元记忆引擎 Meta-Memory', labelColor: '#ef4444' },
  { y: 645, h: 80,  color: 'rgba(30,64,175,0.06)',   border: 'rgba(30,64,175,0.15)',   label: '安全总线 Security Bus',  labelColor: '#1e40af' }
];

class Particle {
  constructor(fromNode, toNode, color, delay, duration) {
    const fromPos = nodePositions[fromNode];
    const toPos = nodePositions[toNode];
    if (!fromPos || !toPos) { this.dead = true; return; }

    this.fromX = fromPos.x + NODE_WIDTH;
    this.fromY = fromPos.y + NODE_HEIGHT / 2;
    this.toX = toPos.x;
    this.toY = toPos.y + NODE_HEIGHT / 2;
    this.color = color;
    this.delay = delay;
    this.duration = Math.max(duration, 300);
    this.progress = 0;
    this.dead = false;
    this.trail = [];
    this.fromNode = fromNode;
    this.toNode = toNode;
  }

  update(elapsed) {
    const localTime = elapsed - this.delay;
    if (localTime < 0) return;
    this.progress = Math.min(localTime / this.duration, 1);

    // Easing: ease-in-out cubic
    const t = this.progress;
    const eased = t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2;

    const currentX = this.fromX + (this.toX - this.fromX) * eased;
    const currentY = this.fromY + (this.toY - this.fromY) * eased;

    this.trail.unshift({ x: currentX, y: currentY, alpha: 1 });
    if (this.trail.length > PARTICLE_TRAIL_LENGTH) {
      this.trail.pop();
    }

    // Activate target node when particle arrives
    if (this.progress >= 0.95 && !this.arrivedNotified) {
      this.arrivedNotified = true;
      activeNodes[this.toNode] = { time: elapsed, color: this.color };
    }

    // Activate source node at start
    if (this.progress > 0 && this.progress < 0.1 && !this.departNotified) {
      this.departNotified = true;
      activeNodes[this.fromNode] = { time: elapsed, color: this.color };
    }

    if (this.progress >= 1) this.dead = true;
  }

  draw(ctx) {
    if (this.trail.length === 0) return;

    // Draw trail with fading glow
    for (let i = 0; i < this.trail.length; i++) {
      const point = this.trail[i];
      const alpha = (1 - i / this.trail.length) * 0.8;
      const size = PARTICLE_SIZE * (1 - i / this.trail.length * 0.6);

      ctx.beginPath();
      ctx.arc(point.x, point.y, size, 0, Math.PI * 2);
      ctx.fillStyle = this.color;
      ctx.globalAlpha = alpha;
      ctx.fill();

      // Outer glow
      if (i < 3) {
        ctx.beginPath();
        ctx.arc(point.x, point.y, size * 2.5, 0, Math.PI * 2);
        const gradient = ctx.createRadialGradient(point.x, point.y, 0, point.x, point.y, size * 2.5);
        gradient.addColorStop(0, this.color);
        gradient.addColorStop(1, 'transparent');
        ctx.fillStyle = gradient;
        ctx.globalAlpha = alpha * 0.4;
        ctx.fill();
      }
    }
    ctx.globalAlpha = 1;
  }
}

function startDataFlowAnimation(dataFlowData) {
  if (!dataFlowData || !dataFlowData.spanSequence || dataFlowData.spanSequence.length === 0) return;

  // Stop any existing animation
  if (animationFrameId) {
    cancelAnimationFrame(animationFrameId);
    animationFrameId = null;
  }

  particles = [];
  activeNodes = {};
  glowEdges = {};
  isAnimating = true;

  const statusEl = document.getElementById('anim-status');
  if (statusEl) {
    statusEl.textContent = '▶ Animating: ' + (dataFlowData.requestType || 'request');
    statusEl.classList.add('active');
  }

  // Build edge lookup from topology
  const edgeLookup = {};
  if (topologyData && topologyData.edges) {
    topologyData.edges.forEach(function(edge) {
      const key = edge.from + '->' + edge.to;
      edgeLookup[key] = edge;
    });
  }

  // Create particles from span sequence
  const spans = dataFlowData.spanSequence;
  const totalLatencyMs = dataFlowData.totalLatencyMs || 1;

  // Time scale: map real latency to animation time (2-6 seconds total)
  const animTimeScale = Math.max(3000, Math.min(6000, totalLatencyMs * 50)) / totalLatencyMs;

  // Build module order from spans
  const moduleOrder = spans.map(function(span) { return span.module; });

  // Create particles for each edge in the flow
  for (let i = 0; i < moduleOrder.length - 1; i++) {
    const fromModule = moduleOrder[i];
    const toModule = moduleOrder[i + 1];
    const fromSpan = spans[i];
    const toSpan = spans[i + 1];

    const edgeKey = fromModule + '->' + toModule;
    const edge = edgeLookup[edgeKey];
    const layerColor = LAYER_COLORS[fromSpan.layer] || '#64748b';

    const delay = fromSpan.startOffsetMs * animTimeScale;
    const duration = Math.max(fromSpan.latencyMs * animTimeScale, 200);

    const particle = new Particle(fromModule, toModule, layerColor, delay, duration);
    if (!particle.dead) {
      particles.push(particle);
      glowEdges[edgeKey] = { color: layerColor, startTime: delay, endTime: delay + duration };
    }
  }

  // Also create particles for edges defined in topology but matching span modules
  if (topologyData && topologyData.edges) {
    const spanModuleSet = new Set(moduleOrder);
    topologyData.edges.forEach(function(edge) {
      if (spanModuleSet.has(edge.from) && spanModuleSet.has(edge.to)) {
        const edgeKey = edge.from + '->' + edge.to;
        if (!glowEdges[edgeKey]) {
          // Find the span for the source module
          const sourceSpan = spans.find(function(s) { return s.module === edge.from; });
          if (sourceSpan) {
            const layerColor = LAYER_COLORS[sourceSpan.layer] || '#64748b';
            const delay = sourceSpan.startOffsetMs * animTimeScale;
            const duration = Math.max(sourceSpan.latencyMs * animTimeScale, 200);
            const particle = new Particle(edge.from, edge.to, layerColor, delay, duration);
            if (!particle.dead) {
              particles.push(particle);
              glowEdges[edgeKey] = { color: layerColor, startTime: delay, endTime: delay + duration };
            }
          }
        }
      }
    });
  }

  animationDuration = 0;
  particles.forEach(function(p) {
    animationDuration = Math.max(animationDuration, p.delay + p.duration);
  });
  animationDuration += 800; // Extra time for final glow

  animationStartTime = performance.now();
  animateFrame();
}

function animateFrame() {
  const elapsed = performance.now() - animationStartTime;

  // Update particles
  particles.forEach(function(p) { p.update(elapsed); });

  // Fade out old active nodes
  Object.keys(activeNodes).forEach(function(nodeId) {
    const nodeAnim = activeNodes[nodeId];
    if (elapsed - nodeAnim.time > 1200) {
      delete activeNodes[nodeId];
    }
  });

  // Redraw topology with animation overlay
  drawTopologyAnimated(elapsed);

  // Continue or stop
  if (elapsed < animationDuration) {
    animationFrameId = requestAnimationFrame(animateFrame);
  } else {
    isAnimating = false;
    const statusEl = document.getElementById('anim-status');
    if (statusEl) {
      statusEl.textContent = '✓ Complete';
      statusEl.classList.remove('active');
      setTimeout(function() { statusEl.textContent = ''; }, 2000);
    }
    // Final static redraw
    drawTopology();
  }
}

function drawTopologyAnimated(elapsed) {
  const canvas = document.getElementById('topology-canvas');
  if (!canvas || !topologyData) return;
  const ctx = canvas.getContext('2d');

  // Use fixed logical coordinate system (1200x800) regardless of display size
  const LOGICAL_WIDTH = 1200;
  const LOGICAL_HEIGHT = 800;
  const dpr = window.devicePixelRatio || 1;
  const cssWidth = canvas.clientWidth || LOGICAL_WIDTH;
  const cssHeight = canvas.clientHeight || LOGICAL_HEIGHT;
  const targetPixelWidth = cssWidth * dpr;
  const targetPixelHeight = cssHeight * dpr;

  if (canvas.width !== targetPixelWidth || canvas.height !== targetPixelHeight) {
    canvas.width = targetPixelWidth;
    canvas.height = targetPixelHeight;
  }

  // Scale from pixel space to logical coordinate space
  const scaleX = targetPixelWidth / LOGICAL_WIDTH;
  const scaleY = targetPixelHeight / LOGICAL_HEIGHT;
  ctx.setTransform(scaleX, 0, 0, scaleY, 0, 0);

  const drawWidth = LOGICAL_WIDTH;
  const drawHeight = LOGICAL_HEIGHT;

  ctx.clearRect(0, 0, drawWidth, drawHeight);

  // Draw layer backgrounds with subtle gradient
  layerBands.forEach(function(layer) {
    // Only draw left half for lifecycle/profile, right half for retrieval/fusion
    let startX = 15;
    let bandWidth = drawWidth - 30;
    if (layer.labelX) {
      startX = layer.labelX - 20;
      bandWidth = drawWidth - startX - 15;
    } else if (layer.label.indexOf('生命周期') >= 0 || layer.label.indexOf('用户画像') >= 0) {
      bandWidth = 370;
    }

    ctx.fillStyle = layer.color;
    ctx.beginPath();
    ctx.roundRect(startX, layer.y, bandWidth, layer.h, 8);
    ctx.fill();

    ctx.strokeStyle = layer.border;
    ctx.lineWidth = 1;
    ctx.stroke();

    ctx.fillStyle = layer.labelColor;
    ctx.globalAlpha = 0.6;
    ctx.font = '10px monospace';
    ctx.fillText(layer.label, (layer.labelX || 20) + 5, layer.y + 14);
    ctx.globalAlpha = 1;
  });

  // Draw edges
  if (topologyData.edges) {
    topologyData.edges.forEach(function(edge) {
      const fromPos = nodePositions[edge.from];
      const toPos = nodePositions[edge.to];
      if (!fromPos || !toPos) return;

      const fromX = fromPos.x + NODE_WIDTH;
      const fromY = fromPos.y + NODE_HEIGHT / 2;
      const toX = toPos.x;
      const toY = toPos.y + NODE_HEIGHT / 2;

      const edgeKey = edge.from + '->' + edge.to;
      const glowInfo = glowEdges[edgeKey];
      const isGlowing = glowInfo && elapsed >= glowInfo.startTime && elapsed <= glowInfo.endTime + 500;

      // Draw curved edge
      const midX = (fromX + toX) / 2;
      const midY = (fromY + toY) / 2;
      const controlOffsetY = Math.abs(toY - fromY) > 50 ? 0 : (Math.random() > 0.5 ? -15 : 15);

      ctx.beginPath();
      ctx.moveTo(fromX, fromY);

      if (Math.abs(fromY - toY) < 5) {
        ctx.lineTo(toX, toY);
      } else {
        ctx.quadraticCurveTo(midX, midY + controlOffsetY, toX, toY);
      }

      if (isGlowing) {
        ctx.strokeStyle = glowInfo.color;
        ctx.lineWidth = 2.5;
        ctx.globalAlpha = 0.8;
        ctx.shadowColor = glowInfo.color;
        ctx.shadowBlur = 12;
      } else {
        ctx.strokeStyle = edge.type === 'parallel' ? 'rgba(139,92,246,0.3)' :
                          edge.type === 'merge' ? 'rgba(245,158,11,0.3)' : 'rgba(71,85,105,0.4)';
        ctx.lineWidth = 1;
        ctx.globalAlpha = 0.6;
        ctx.shadowBlur = 0;
      }

      if (edge.type === 'parallel' && !isGlowing) {
        ctx.setLineDash([4, 4]);
      } else {
        ctx.setLineDash([]);
      }

      ctx.stroke();
      ctx.setLineDash([]);
      ctx.shadowBlur = 0;
      ctx.globalAlpha = 1;

      // Arrow head
      const angle = Math.atan2(toY - fromY, toX - fromX);
      const arrowSize = isGlowing ? 8 : 5;
      ctx.beginPath();
      ctx.moveTo(toX, toY);
      ctx.lineTo(toX - arrowSize * Math.cos(angle - 0.35), toY - arrowSize * Math.sin(angle - 0.35));
      ctx.lineTo(toX - arrowSize * Math.cos(angle + 0.35), toY - arrowSize * Math.sin(angle + 0.35));
      ctx.closePath();
      ctx.fillStyle = isGlowing ? glowInfo.color : 'rgba(71,85,105,0.5)';
      ctx.globalAlpha = isGlowing ? 0.9 : 0.5;
      ctx.fill();
      ctx.globalAlpha = 1;
    });
  }

  // Draw nodes
  if (topologyData.nodes) {
    topologyData.nodes.forEach(function(node) {
      const pos = nodePositions[node.id];
      if (!pos) return;

      const isActive = activeNodes[node.id];
      const glowFactor = isActive ? Math.min(1, Math.max(0, 1 - (elapsed - isActive.time) / 1200)) : 0;
      const nodeColor = isActive ? isActive.color : node.color;

      // Node shadow/glow
      if (glowFactor > 0) {
        ctx.shadowColor = nodeColor;
        ctx.shadowBlur = 25 * glowFactor;
      }

      // Node background with gradient
      const gradient = ctx.createLinearGradient(pos.x, pos.y, pos.x + NODE_WIDTH, pos.y + NODE_HEIGHT);
      if (glowFactor > 0) {
        gradient.addColorStop(0, nodeColor + Math.round(80 + 100 * glowFactor).toString(16));
        gradient.addColorStop(1, nodeColor + Math.round(40 + 60 * glowFactor).toString(16));
      } else {
        gradient.addColorStop(0, nodeColor + '25');
        gradient.addColorStop(1, nodeColor + '15');
      }

      ctx.fillStyle = gradient;
      ctx.beginPath();
      ctx.roundRect(pos.x, pos.y, NODE_WIDTH, NODE_HEIGHT, 6);
      ctx.fill();

      // Node border
      ctx.strokeStyle = glowFactor > 0 ? nodeColor : (nodeColor + '80');
      ctx.lineWidth = glowFactor > 0 ? 2 : 1;
      ctx.stroke();
      ctx.shadowBlur = 0;

      // Pulse ring when active
      if (glowFactor > 0.2) {
        const pulseRadius = NODE_WIDTH / 2 + 15 * (1 - glowFactor);
        ctx.beginPath();
        ctx.arc(pos.x + NODE_WIDTH / 2, pos.y + NODE_HEIGHT / 2, pulseRadius, 0, Math.PI * 2);
        ctx.strokeStyle = nodeColor;
        ctx.lineWidth = 1.5;
        ctx.globalAlpha = glowFactor * 0.4;
        ctx.stroke();
        ctx.globalAlpha = 1;
      }

      // Node label
      ctx.fillStyle = glowFactor > 0 ? '#ffffff' : '#e2e8f0';
      ctx.font = (glowFactor > 0 ? 'bold ' : '') + '10px monospace';
      ctx.fillText(node.label, pos.x + 6, pos.y + 14);

      // Latency text
      ctx.fillStyle = glowFactor > 0 ? '#ffffff' : '#94a3b8';
      ctx.font = '9px monospace';
      const latencyText = node.avgLatencyMs > 0 ? node.avgLatencyMs.toFixed(1) + 'ms' : '-';
      ctx.fillText(latencyText, pos.x + 6, pos.y + 27);

      // Call count badge
      if (node.callCount > 0) {
        const badgeText = String(node.callCount);
        const badgeWidth = ctx.measureText(badgeText).width + 8;
        ctx.fillStyle = nodeColor + '60';
        ctx.beginPath();
        ctx.roundRect(pos.x + NODE_WIDTH - badgeWidth - 4, pos.y + 4, badgeWidth, 14, 3);
        ctx.fill();
        ctx.fillStyle = '#e2e8f0';
        ctx.font = '8px monospace';
        ctx.fillText(badgeText, pos.x + NODE_WIDTH - badgeWidth, pos.y + 14);
      }
    });
  }

  // Draw particles on top
  particles.forEach(function(p) {
    if (!p.dead) p.draw(ctx);
  });
}

// ============================================================
// API Helpers
// ============================================================
async function fetchJson(url) {
  try {
    const response = await fetch(url);
    return await response.json();
  } catch (error) {
    console.error('Fetch error:', url, error);
    return null;
  }
}

async function postJson(url, data) {
  try {
    const response = await fetch(url, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(data)
    });
    return await response.json();
  } catch (error) {
    console.error('Post error:', url, error);
    return null;
  }
}

// ============================================================
// Overview Panel
// ============================================================
async function refreshOverview() {
  const data = await fetchJson('/api/v1/overview');
  if (!data) return;

  setStatValue('stat-total-requests', formatNumber(data.requests.totalCount));
  setStatValue('stat-active-requests', data.requests.activeCount);
  setStatValue('stat-avg-latency', data.requests.avgLatencyMs.toFixed(1) + 'ms');
  setStatValue('stat-p99-latency', data.requests.p99LatencyMs.toFixed(1) + 'ms');
  setStatValue('stat-emu-count', formatNumber(data.memory.emuCount));
  setStatValue('stat-smk-count', data.memory.smkCount);
  setStatValue('stat-skill-count', data.memory.skillCount);
  setStatValue('stat-ram-usage', data.memory.ramUsageMb.toFixed(0) + '/' + data.memory.ramLimitMb.toFixed(0) + 'MB');
}

function setStatValue(elementId, newValue) {
  const element = document.getElementById(elementId);
  if (!element) return;
  const oldValue = element.textContent;
  element.textContent = newValue;
  if (oldValue !== String(newValue) && oldValue !== '0') {
    element.classList.add('updated');
    setTimeout(function() { element.classList.remove('updated'); }, 1000);
  }
}

// ============================================================
// Topology Panel
// ============================================================
async function refreshTopology() {
  topologyData = await fetchJson('/api/v1/topology');
  if (!topologyData) return;
  if (!isAnimating) drawTopology();
  renderLegend();
}

function drawTopology() {
  // Clear animation state for clean static redraw
  activeNodes = {};
  glowEdges = {};
  particles = [];
  drawTopologyAnimated(-1); // negative elapsed = no animation
}

function renderLegend() {
  const container = document.getElementById('topology-legend');
  if (!container || !topologyData || !topologyData.layers) return;

  let html = '';
  topologyData.layers.forEach(function(layer) {
    html += '<span class="legend-item"><span class="legend-dot" style="background:' + layer.color + ';box-shadow:0 0 6px ' + layer.color + '"></span>' + layer.label + '</span>';
  });
  container.innerHTML = html;
}

// ============================================================
// Traces Panel
// ============================================================
async function refreshTraces() {
  const data = await fetchJson('/api/v1/traces?count=30');
  if (!data || !data.traces) return;

  recentTraces = data.traces;

  // Update latency history for chart
  latencyHistory = [];
  data.traces.forEach(function(trace) {
    latencyHistory.push(trace.totalLatencyMs);
  });
  if (latencyHistory.length > MAX_LATENCY_HISTORY) {
    latencyHistory = latencyHistory.slice(-MAX_LATENCY_HISTORY);
  }

  renderTraceTable();
  drawLatencyChart();
  renderModuleBreakdown();
}

function renderTraceTable() {
  const tbody = document.getElementById('trace-table-body');
  if (!tbody) return;

  if (recentTraces.length === 0) {
    tbody.innerHTML = '<tr><td colspan="7" class="empty-row">暂无请求数据 — 点击上方 Simulate 按钮生成数据</td></tr>';
    return;
  }

  let html = '';
  recentTraces.forEach(function(trace, index) {
    const statusClass = trace.hasError ? 'status-error' :
                        trace.actionRejected ? 'status-rejected' : 'status-ok';
    const statusText = trace.hasError ? '\u2717 Error' :
                       trace.actionRejected ? '\u26A0 Rejected' : '\u2713 OK';

    html += '<tr onclick="window.showTraceDetail(\'' + trace.traceId + '\')">' +
      '<td>' + (index + 1) + '</td>' +
      '<td class="trace-id">' + trace.traceId.substring(0, 20) + '...</td>' +
      '<td class="trace-type">' + trace.requestType + '</td>' +
      '<td class="trace-latency">' + trace.totalLatencyMs.toFixed(1) + 'ms</td>' +
      '<td class="trace-confidence">' + (trace.finalConfidence > 0 ? trace.finalConfidence.toFixed(2) : '-') + '</td>' +
      '<td class="trace-path">' + (trace.decisionPath || '-') + '</td>' +
      '<td class="' + statusClass + '">' + statusText + '</td>' +
      '</tr>';
  });

  tbody.innerHTML = html;
}

// ============================================================
// Trace Detail Panel
// ============================================================
window.showTraceDetail = async function(traceId) {
  const data = await fetchJson('/api/v1/traces/' + traceId);
  if (!data || data.error_code) return;

  const detailPanel = document.getElementById('detail-panel');
  detailPanel.classList.remove('hidden');

  const header = document.getElementById('detail-header');
  header.innerHTML =
    '<div class="detail-field"><span class="detail-label">Trace:</span><span class="detail-value">' + data.traceId + '</span></div>' +
    '<div class="detail-field"><span class="detail-label">Type:</span><span class="detail-value">' + data.requestType + '</span></div>' +
    '<div class="detail-field"><span class="detail-label">Total:</span><span class="detail-value">' + data.totalLatencyMs.toFixed(1) + 'ms</span></div>' +
    '<div class="detail-field"><span class="detail-label">Confidence:</span><span class="detail-value">' + data.finalConfidence.toFixed(2) + '</span></div>' +
    '<div class="detail-field"><span class="detail-label">Path:</span><span class="detail-value">' + (data.decisionPath || '-') + '</span></div>' +
    '<div class="detail-field"><span class="detail-label">Input:</span><span class="detail-value">' + escapeHtml(data.inputSummary) + '</span></div>';

  renderWaterfall(data);
  detailPanel.scrollIntoView({ behavior: 'smooth' });
};

function renderWaterfall(traceData) {
  const container = document.getElementById('waterfall-chart');
  if (!container) return;

  const totalMs = traceData.totalLatencyMs || 1;

  let allSpans = [];
  (traceData.spans || []).forEach(function(span) {
    if (span.children && span.children.length > 0) {
      span.children.forEach(function(child) { allSpans.push(child); });
    } else {
      allSpans.push(span);
    }
  });

  let html = '';
  allSpans.forEach(function(span) {
    const leftPercent = Math.min((span.startOffsetMs / totalMs) * 100, 99.5);
    const widthPercent = Math.min(Math.max((span.latencyMs / totalMs) * 100, 0.5), 100 - leftPercent);
    const color = LAYER_COLORS[span.layerName] || '#64748b';
    const parallelTag = span.parallel ? '<span class="parallel-indicator">\u2225</span>' : '';

    html += '<div class="waterfall-bar-row" onclick="window.showSpanDetail(this)" ' +
      'data-span=\'' + escapeHtml(JSON.stringify(span)) + '\'>' +
      '<div class="waterfall-label">' + span.moduleName + parallelTag + '</div>' +
      '<div class="waterfall-bar-container">' +
      '<div class="waterfall-bar" style="left:' + leftPercent + '%;width:' + widthPercent + '%;background:' + color + ';box-shadow:0 0 8px ' + color + '50"></div>' +
      '</div>' +
      '<div class="waterfall-time">' + span.latencyMs.toFixed(1) + 'ms</div>' +
      '</div>';
  });

  html += '<div class="waterfall-bar-row">' +
    '<div class="waterfall-label" style="font-weight:bold">Total</div>' +
    '<div class="waterfall-bar-container">' +
    '<div class="waterfall-bar" style="left:0;width:100%;background:linear-gradient(90deg,#3b82f6,#10b981,#8b5cf6,#ef4444);box-shadow:0 0 12px rgba(139,92,246,0.3)"></div>' +
    '</div>' +
    '<div class="waterfall-time" style="font-weight:bold">' + totalMs.toFixed(1) + 'ms</div>' +
    '</div>';

  container.innerHTML = html;
}

window.showSpanDetail = function(element) {
  try {
    const span = JSON.parse(element.getAttribute('data-span'));
    const container = document.getElementById('span-detail-container');
    const content = document.getElementById('span-detail-content');
    container.classList.remove('hidden');

    let html = '<div class="attr-row"><span class="attr-key">Module:</span><span class="attr-value">' + span.moduleName + '</span></div>' +
      '<div class="attr-row"><span class="attr-key">Layer:</span><span class="attr-value">' + span.layerName + '</span></div>' +
      '<div class="attr-row"><span class="attr-key">Latency:</span><span class="attr-value">' + span.latencyMs.toFixed(2) + 'ms</span></div>' +
      '<div class="attr-row"><span class="attr-key">Input:</span><span class="attr-value">' + escapeHtml(span.inputSummary || '-') + '</span></div>' +
      '<div class="attr-row"><span class="attr-key">Output:</span><span class="attr-value">' + escapeHtml(span.outputSummary || '-') + '</span></div>';

    if (span.stateTransition) {
      html += '<div class="attr-row"><span class="attr-key">State Transition:</span><span class="attr-value">' + escapeHtml(span.stateTransition) + '</span></div>';
    }
    if (span.hasError) {
      html += '<div class="attr-row"><span class="attr-key" style="color:#ef4444">Error:</span><span class="attr-value" style="color:#ef4444">' + escapeHtml(span.errorMessage) + '</span></div>';
    }
    if (span.attributes && Object.keys(span.attributes).length > 0) {
      html += '<div style="margin-top:8px;padding-top:8px;border-top:1px solid #475569">';
      html += '<div style="color:#64748b;font-size:11px;margin-bottom:4px">ATTRIBUTES</div>';
      Object.keys(span.attributes).forEach(function(key) {
        html += '<div class="attr-row"><span class="attr-key">' + escapeHtml(key) + ':</span><span class="attr-value">' + escapeHtml(span.attributes[key]) + '</span></div>';
      });
      html += '</div>';
    }
    content.innerHTML = html;
  } catch (e) {
    console.error('Failed to parse span data', e);
  }
};

// ============================================================
// Latency Chart (Canvas) with gradient fill
// ============================================================
function drawLatencyChart() {
  const canvas = document.getElementById('latency-chart');
  if (!canvas || latencyHistory.length === 0) return;
  const ctx = canvas.getContext('2d');
  const width = canvas.width;
  const height = canvas.height;
  const padding = { top: 20, right: 10, bottom: 25, left: 45 };

  ctx.clearRect(0, 0, width, height);

  const chartWidth = width - padding.left - padding.right;
  const chartHeight = height - padding.top - padding.bottom;
  const maxLatency = Math.max(...latencyHistory, 10);
  const yScale = chartHeight / maxLatency;
  const xStep = chartWidth / Math.max(latencyHistory.length - 1, 1);

  // Grid lines
  ctx.strokeStyle = 'rgba(55,65,81,0.5)';
  ctx.lineWidth = 0.5;
  for (let i = 0; i <= 4; i++) {
    const y = padding.top + (chartHeight / 4) * i;
    ctx.beginPath();
    ctx.moveTo(padding.left, y);
    ctx.lineTo(width - padding.right, y);
    ctx.stroke();
    ctx.fillStyle = '#64748b';
    ctx.font = '10px monospace';
    ctx.textAlign = 'right';
    ctx.fillText((maxLatency - (maxLatency / 4) * i).toFixed(0) + 'ms', padding.left - 5, y + 4);
  }

  // Line with glow
  ctx.beginPath();
  ctx.strokeStyle = '#3b82f6';
  ctx.lineWidth = 2;
  ctx.shadowColor = '#3b82f6';
  ctx.shadowBlur = 8;
  latencyHistory.forEach(function(latency, index) {
    const x = padding.left + index * xStep;
    const y = padding.top + chartHeight - (latency * yScale);
    if (index === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  });
  ctx.stroke();
  ctx.shadowBlur = 0;

  // Gradient fill
  ctx.lineTo(padding.left + (latencyHistory.length - 1) * xStep, padding.top + chartHeight);
  ctx.lineTo(padding.left, padding.top + chartHeight);
  ctx.closePath();
  const fillGradient = ctx.createLinearGradient(0, padding.top, 0, padding.top + chartHeight);
  fillGradient.addColorStop(0, 'rgba(59,130,246,0.2)');
  fillGradient.addColorStop(1, 'rgba(59,130,246,0.02)');
  ctx.fillStyle = fillGradient;
  ctx.fill();

  // Data points
  latencyHistory.forEach(function(latency, index) {
    const x = padding.left + index * xStep;
    const y = padding.top + chartHeight - (latency * yScale);
    ctx.beginPath();
    ctx.arc(x, y, 3, 0, Math.PI * 2);
    ctx.fillStyle = '#3b82f6';
    ctx.fill();
    ctx.strokeStyle = '#1e293b';
    ctx.lineWidth = 1;
    ctx.stroke();
  });
}

// ============================================================
// Module Breakdown
// ============================================================
async function renderModuleBreakdown() {
  const data = await fetchJson('/api/v1/topology');
  if (!data || !data.nodes) return;

  const container = document.getElementById('module-breakdown');
  if (!container) return;

  const sortedNodes = data.nodes.filter(function(n) { return n.avgLatencyMs > 0; })
    .sort(function(a, b) { return b.avgLatencyMs - a.avgLatencyMs; });

  const totalLatency = sortedNodes.reduce(function(sum, n) { return sum + n.avgLatencyMs; }, 0) || 1;

  let html = '';
  sortedNodes.slice(0, 8).forEach(function(node) {
    const percent = (node.avgLatencyMs / totalLatency * 100).toFixed(1);
    html += '<div class="breakdown-row">' +
      '<div class="breakdown-label">' + node.label + '</div>' +
      '<div class="breakdown-bar-bg"><div class="breakdown-bar" style="width:' + percent + '%;background:' + node.color + ';box-shadow:0 0 6px ' + node.color + '40"></div></div>' +
      '<div class="breakdown-value">' + percent + '%</div>' +
      '</div>';
  });

  container.innerHTML = html;
}

// ============================================================
// Memory Panel
// ============================================================
async function refreshMemory() {
  const data = await fetchJson('/api/v1/memory');
  if (!data) return;

  const emuStats = document.getElementById('emu-stats');
  if (emuStats) {
    emuStats.innerHTML =
      '<div class="memory-stat-row"><span class="memory-stat-label">Total:</span><span class="memory-stat-value">' + (data.emu.totalCount || 0) + '</span></div>';
  }

  const smkStats = document.getElementById('smk-stats');
  if (smkStats) {
    smkStats.innerHTML =
      '<div class="memory-stat-row"><span class="memory-stat-label">Total:</span><span class="memory-stat-value">' + (data.smk.totalCount || 0) + '</span></div>';
  }

  const skillStats = document.getElementById('skill-stats');
  if (skillStats) {
    skillStats.innerHTML =
      '<div class="memory-stat-row"><span class="memory-stat-label">Total:</span><span class="memory-stat-value">' + (data.skill.totalCount || 0) + '</span></div>' +
      '<div class="memory-stat-row"><span class="memory-stat-label">Index:</span><span class="memory-stat-value">' + (data.index.healthy ? '\u2713 Healthy' : '\u2717 Unhealthy') + '</span></div>';
  }
}

// ============================================================
// SSE (Server-Sent Events) with Data Flow Animation
// ============================================================
function connectSSE() {
  const eventSource = new EventSource('/api/v1/events');

  eventSource.addEventListener('trace_completed', function(event) {
    try {
      // Parse the data flow animation data from the SSE event
      const animData = JSON.parse(event.data);

      // Trigger the beautiful particle animation
      if (animData && animData.spanSequence && animData.spanSequence.length > 0) {
        startDataFlowAnimation(animData);
      }

      // Refresh data panels
      refreshTraces();
      refreshTopology();
      refreshOverview();

      // Flash the live indicator
      const liveDot = document.getElementById('live-indicator');
      if (liveDot) {
        liveDot.style.background = '#f59e0b';
        liveDot.style.boxShadow = '0 0 12px rgba(245,158,11,0.8)';
        setTimeout(function() {
          liveDot.style.background = '#22c55e';
          liveDot.style.boxShadow = '0 0 8px rgba(34,197,94,0.6)';
        }, 500);
      }
    } catch (e) {
      console.error('SSE trace_completed error', e);
      refreshTraces();
      refreshOverview();
    }
  });

  eventSource.addEventListener('status_update', function(event) {
    try {
      const data = JSON.parse(event.data);
      setStatValue('stat-active-requests', data.activeRequests || 0);
      setStatValue('stat-avg-latency', (data.avgLatencyMs || 0).toFixed(1) + 'ms');
      setStatValue('stat-p99-latency', (data.p99LatencyMs || 0).toFixed(1) + 'ms');
      setStatValue('stat-emu-count', formatNumber(data.emuCount || 0));
      setStatValue('stat-smk-count', data.smkCount || 0);
      setStatValue('stat-skill-count', data.skillCount || 0);
      setStatValue('stat-ram-usage', (data.ramUsageMb || 0).toFixed(0) + '/95MB');
    } catch (e) {
      console.error('SSE status_update error', e);
    }
  });

  eventSource.onerror = function() {
    const liveText = document.getElementById('live-text');
    if (liveText) liveText.textContent = 'Reconnecting...';
    const liveDot = document.getElementById('live-indicator');
    if (liveDot) {
      liveDot.style.background = '#ef4444';
      liveDot.style.boxShadow = '0 0 8px rgba(239,68,68,0.6)';
    }
    setTimeout(function() {
      const newLiveText = document.getElementById('live-text');
      if (newLiveText) newLiveText.textContent = 'Live';
    }, 5000);
  };

  eventSource.onopen = function() {
    const liveText = document.getElementById('live-text');
    if (liveText) liveText.textContent = 'Live';
    const liveDot = document.getElementById('live-indicator');
    if (liveDot) {
      liveDot.style.background = '#22c55e';
      liveDot.style.boxShadow = '0 0 8px rgba(34,197,94,0.6)';
    }
  };
}

// ============================================================
// Simulate Buttons
// ============================================================
function setupSimulateButtons() {
  const processBtn = document.getElementById('sim-process-btn');
  if (processBtn) {
    processBtn.addEventListener('click', async function() {
      processBtn.disabled = true;
      processBtn.textContent = '\u26A1 Sending...';
      await postJson('/api/v1/simulate', {});
      setTimeout(function() {
        processBtn.disabled = false;
        processBtn.textContent = '\u26A1 Simulate';
      }, 1000);
    });
  }

  const retrieveBtn = document.getElementById('sim-retrieve-btn');
  if (retrieveBtn) {
    retrieveBtn.addEventListener('click', async function() {
      retrieveBtn.disabled = true;
      retrieveBtn.textContent = '\uD83D\uDD0D Sending...';
      await postJson('/api/v1/simulate', { type: 'retrieve_memory', query: 'temperature preferences', user_id: 'test_user' });
      setTimeout(function() {
        retrieveBtn.disabled = false;
        retrieveBtn.textContent = '\uD83D\uDD0D Retrieve';
      }, 1000);
    });
  }
}

// ============================================================
// Tracing Toggle
// ============================================================
function setupTracingToggle() {
  const toggle = document.getElementById('tracing-toggle');
  if (!toggle) return;
  toggle.addEventListener('change', function() {
    postJson('/api/v1/config/tracing', { enabled: toggle.checked });
  });
}

// ============================================================
// Close Detail Panel
// ============================================================
function setupCloseDetail() {
  const closeBtn = document.getElementById('close-detail');
  if (!closeBtn) return;
  closeBtn.addEventListener('click', function() {
    document.getElementById('detail-panel').classList.add('hidden');
    document.getElementById('span-detail-container').classList.add('hidden');
  });
}

// ============================================================
// Utility Functions
// ============================================================
function setText(elementId, text) {
  var element = document.getElementById(elementId);
  if (element) element.textContent = text;
}

function formatNumber(num) {
  if (num >= 1000000) return (num / 1000000).toFixed(1) + 'M';
  if (num >= 1000) return (num / 1000).toFixed(1) + 'K';
  return String(num);
}

function escapeHtml(text) {
  if (!text) return '';
  var div = document.createElement('div');
  div.textContent = text;
  return div.innerHTML;
}

// ============================================================
// Tab Switching
// ============================================================
function setupTabSwitching() {
  const tabBtns = document.querySelectorAll('.tab-btn');
  const appPanel = document.getElementById('app');
  const benchmarkPanel = document.getElementById('benchmark-panel');
  const benchmarkIframe = document.getElementById('benchmark-iframe');
  const benchmarkPlaceholder = document.getElementById('benchmark-placeholder');

  tabBtns.forEach(function(btn) {
    btn.addEventListener('click', function() {
      const tab = btn.getAttribute('data-tab');
      
      // Update active state
      tabBtns.forEach(function(b) { b.classList.remove('tab-btn-active'); });
      btn.classList.add('tab-btn-active');
      
      // Switch panels
      if (tab === 'benchmark') {
        appPanel.classList.add('hidden');
        benchmarkPanel.classList.remove('hidden');
        // Try to load benchmark iframe
        benchmarkIframe.style.display = 'block';
        benchmarkPlaceholder.style.display = 'none';
      } else {
        appPanel.classList.remove('hidden');
        benchmarkPanel.classList.add('hidden');
      }
    });
  });

  // Handle iframe load error
  benchmarkIframe.onerror = function() {
    benchmarkIframe.style.display = 'none';
    benchmarkPlaceholder.style.display = 'block';
  };

  // Check if benchmark is available
  window.retryBenchmark = function() {
    benchmarkIframe.src = benchmarkIframe.src;
    benchmarkIframe.style.display = 'block';
    benchmarkPlaceholder.style.display = 'none';
  };
}

// ============================================================
// Initialization
// ============================================================
async function initialize() {
  setupTracingToggle();
  setupCloseDetail();
  setupSimulateButtons();
  setupTabSwitching();

  // Parallel initial data fetch
  await Promise.all([
    refreshOverview(),
    refreshTopology(),
    refreshTraces(),
    refreshMemory()
  ]);

  // Connect SSE for real-time updates
  connectSSE();

  // Also fetch initial dataflow to show animation if there's existing data
  const initialDataFlow = await fetchJson('/api/v1/dataflow');
  if (initialDataFlow && initialDataFlow.spanSequence && initialDataFlow.spanSequence.length > 0) {
    setTimeout(function() { startDataFlowAnimation(initialDataFlow); }, 500);
  }

  // Periodic refresh as fallback
  setInterval(function() {
    refreshOverview();
    refreshMemory();
  }, 10000);

  setInterval(refreshTraces, 5000);
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', initialize);
} else {
  initialize();
}

})();
)JS";
}

} // namespace neuromem
