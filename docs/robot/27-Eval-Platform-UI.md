# MemStone 评测平台 UI（浏览器）

**文档编号：** NM-ROBOT-EVAL-UI-20261212  
**分支：** `feature/robot-memstone`  
**目标：** 自动化测试 / 评测不是「一堆脚本」，而是 **可在浏览器操作的平台**：跑评测、看阶段、发现问题、触发 OPC 自愈再测、读证据。

**关联：** [25 使用指南](./25-Automock-Platform-User-Guide.md)、[26 OPC Autopilot](./26-OPC-Eval-Autopilot.md)、座舱看板 `benchmarks/DASHBOARD_USAGE.md`

---

## 1. 一键打开平台

```bash
./scripts/run_robot_eval_platform.sh
# 浏览器打开 http://127.0.0.1:8100
```

| 端口 | 产品 |
|------|------|
| **:8100** | **机器人 MemStone Eval Platform**（本页） |
| :8000 | 座舱四套 benchmark 实时看板（既有） |

依赖与座舱看板相同：`fastapi` / `uvicorn` / `websockets`（`benchmarks/requirements.txt`）。

---

## 2. 平台能做什么（相对脚本）

| 能力 | UI | 脚本 |
|------|----|------|
| 选模式启动评测 | ✅ 按钮 | ✅ CLI |
| 实时日志 | ✅ WebSocket | 终端 |
| 阶段红绿灯 | ✅ | JSON 报告 |
| 问题分类（可自愈 / 人工） | ✅ Findings 面板 | OPC JSON |
| 一键 OPC 闭环 | ✅ | `run_robot_opc_autopilot.sh` |
| 证据摘要 | ✅ LATEST_SUMMARY | 文件 |

CLI 仍保留给 CI / git hook；**日常 OPC 操作以浏览器平台为主入口**。

---

## 3. 页面结构

1. **品牌区** — MemStone Eval  
2. **运行评测** — OPC / Offline / Sim HIL / Precommit / Live / OPC 全量  
3. **评测阶段** — generate → contracts → lint → Agent → Sim HIL → live  
4. **用例过程与效果** — 数据集 / Agent / Sim HIL / FaceID 开源集 下钻（过程时间线 + 期望/实际对照）  
5. **发现问题** — Autopilot triage  
6. **自愈轨迹** — heal attempts  
7. **运行日志 + 证据摘要**

### 3.1 用例浏览器

| Tab | 数据来源 | 过程 | 效果 |
|-----|----------|------|------|
| 数据集 | `data/benchmarks/robot/*.json` | encode events（含 guest） | query 期望 vs live 召回 hit/retrieved |
| Agent 剧本 | `agent_scenarios/*.json` | 每回合 utterance / policy / plan RPC | offline 断言 + live emu_id / decision_path / retrieved |
| Sim HIL | `sim_hil_missions/*.json` | embodiment / session / agent_turn 步骤 | 每步 ok / errors / detail |

未跑 live 时仍可浏览**定义与 offline 结果**；效果里会标注「尚未执行 live」。

---

## 4. API（给扩展 / Agent 用）

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/` | UI |
| GET | `/api/health` | 探活 |
| GET | `/api/snapshot` | 报告 + OPC + **catalog 摘要** + 日志尾 |
| GET | `/api/cases` | 全部用例目录（可 `?kind=dataset\|agent\|sim_hil`） |
| GET | `/api/cases/{kind}/{id}` | 单用例：definition + process + effects |
| GET | `/api/report` | 原始 automock_report |
| POST | `/api/run` | `{"mode":"opc\|offline\|sim-hil\|precommit\|live\|opc-all\|nightly"}` |
| GET | `/api/ops` | 证据 LATEST / nightly LATEST / rounds 指针 |
| WS | `/ws` | 实时 log / run_finished / snapshot |

---

## 5. 与 OPC / 门禁关系

```text
浏览器平台 ──跑──► automock / sim_hil / precommit / opc_autopilot
                │
                ├── 写 automock_report.json
                ├── 写 opc_autopilot/LATEST*
                └── UI 刷新 Findings / 阶段 / 摘要
```

CI 仍用：

```bash
./scripts/run_robot_precommit_gate.sh
./scripts/run_robot_release_gate.sh
```

---

## 6. 文件

| 路径 | 角色 |
|------|------|
| `benchmarks/robot/platform/eval_platform_server.py` | FastAPI 服务 |
| `benchmarks/robot/platform/eval_platform.html` | 控制台 UI |
| `benchmarks/robot/platform/case_catalog.py` | 用例目录：定义 ⊕ 执行结果 |
| `scripts/run_robot_eval_platform.sh` | 启动器 |

*维护：新增可运行 mode 时，同步改 server `_command_for_mode`、本页 §2/§4 与 HTML 按钮；新增用例类型时改 `case_catalog.py` 与 §3.1。*
