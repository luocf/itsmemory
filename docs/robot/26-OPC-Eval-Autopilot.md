# OPC 评测自动驾驶（一人公司量产闭环）

**文档编号：** NM-ROBOT-OPC-AUTOPILOT-20261212  
**分支：** `feature/robot-memstone`  
**目标：** 把自动化测试平台升级为 **评测平台 + 问题发现 + 安全自愈 + 再测**，让一人公司也能按量产节奏交付。

**关联：** [25 使用指南](./25-Automock-Platform-User-Guide.md)、[22 证据验收](./22-Evidence-and-Acceptance.md)、[24 Sim HIL](./24-Sim-HIL-Integration.md)

---

## 1. 为什么要 Autopilot

OPC（一人公司）没有专职 QA / 多测试工程师。平台必须：

1. **自动发现问题**（门禁红、分数掉、剧本挂）  
2. **自动分类**（环境/数据可自愈 vs 代码需人改）  
3. **安全自愈**（只修夹具/脚本权限/拉起本地服务，**不静默改业务逻辑**）  
4. **自动再测**（heal 后再跑，直到绿或只剩人工项）  
5. **留下证据**（JSON + Markdown 摘要，可进发版材料）

> 边界：Autopilot **不是**全自动改 C++ 内核的黑盒 AI。逻辑缺陷会标成 `MANUAL_*`，由你或 Cursor Agent 改代码后再跑同一入口。

---

## 2. 闭环图

```text
┌─────────────┐
│  Eval Run   │  automock / Sim HIL / live
└──────┬──────┘
       ▼
┌─────────────┐
│  Triage     │  解析 automock_report → Finding[]
└──────┬──────┘
       ▼
   全绿？ ──yes──► 证据包 LATEST_SUMMARY.md → 结束
       │ no
       ▼
┌─────────────┐
│ Safe Heal   │  再生数据集 / chmod / 起 neuromem_server …
└──────┬──────┘
       ▼
   无可自愈？ ──yes──► 输出 MANUAL checklist → 人改代码
       │ no
       ▼
   回到 Eval Run（最多 N 次）
```

---

## 3. 一键命令（日常量产节奏）

**推荐：** 浏览器平台一点即跑（见 [27](./27-Eval-Platform-UI.md)）：

```bash
./scripts/run_robot_eval_platform.sh   # http://127.0.0.1:8100 →「OPC 自动驾驶」
```

CLI 等价：

```bash
# 日常：offline 评测自动驾驶（推荐提交前 / CI）
./scripts/run_robot_opc_autopilot.sh offline

# 模拟真机 + 必要时自动起服务
./scripts/run_robot_opc_autopilot.sh sim-hil

# 全量：offline →（有服务或可拉起）live
./scripts/run_robot_opc_autopilot.sh all --max-attempts=3

# 发版证据仍用 release gate
./scripts/run_robot_release_gate.sh
```

产物：

| 路径 | 含义 |
|------|------|
| `benchmarks/benchmark_results/robot/opc_autopilot/LATEST.json` | 完整闭环机器可读 |
| `.../opc_autopilot/LATEST_SUMMARY.md` | 一人可读：发现了什么、自愈了什么、还要你改什么 |
| `.../opc_autopilot/autopilot_*.json` | 历史 stamp |

---

## 4. 问题分类（自动发现问题）

| code | 含义 | 能否自愈 |
|------|------|----------|
| `GENERATE_FAILED` / `DATASET_LINT_FAILED` | 数据集生成或 lint 失败 | ✅ 清空并重生 fixture 后再测 |
| `LIVE_SKIPPED_NO_SERVER` / `LIVE_GATE_FAILED` | 无服务或 live 分数/子门禁失败 | ✅ 尝试拉起本地 server + 重跑 |
| `CONTRACT_CHECKS_FAILED` | 契约检查红（缺文件/字段） | ❌ 人工恢复资产 |
| `AGENT_HARNESS_FAILED` | Agent 剧本/策略映射失败 | ❌ 改 scenario 或 dialogue_agent |
| `SIM_HIL_OFFLINE_FAILED` | HIL 剧本 schema 失败 | ❌ 改 sim_hil_missions |
| `UNKNOWN_FAILURE` | 未识别 | 先重跑 offline |

---

## 5. 「解决问题」的两层定义（务实）

### 5.1 Autopilot 自动解决（安全）

- 重建 `data/benchmarks/robot/*.json`  
- 脚本可执行位  
- 拉起 `./build/neuromem_server`（独立 data_dir）  
- 失败后自动再跑评测  

### 5.2 人 / Cursor Agent 解决（代码）

当 `LATEST_SUMMARY.md` 列出 `MANUAL_*`：

1. 按 finding 打开对应 stage 证据  
2. 改代码或剧本  
3. **再跑同一命令** `./scripts/run_robot_opc_autopilot.sh …`  
4. 绿了再 `precommit` / `release_gate`  

这就是 OPC 的「测 → 发现 → 修 → 再测」量产节奏；Autopilot 负责把第 1 步和第 3 步压到一条命令。

---

## 6. 与现有平台关系

| 组件 | 角色 |
|------|------|
| automock | **评测执行器**（分数与契约） |
| Agent / Sim HIL | **场景与联调评测** |
| **OPC Autopilot** | **元控制：发现 / 分类 / 自愈 / 再测** |
| release gate | **发版冻结证据** |

使用顺序建议：

```text
开发中： opc_autopilot offline
联调日： opc_autopilot sim-hil 或 all
提交前： run_robot_precommit_gate.sh
发版：   run_robot_release_gate.sh
```

---

## 7. 量产就绪检查（OPC 版）

同时满足即可认为「测试/评测工具达到量产可用」：

1. `./scripts/run_robot_opc_autopilot.sh offline` 退出 0  
2. `LATEST_SUMMARY.md` 无 blocker MANUAL（或已人工清零后再跑绿）  
3. `./scripts/run_robot_precommit_gate.sh` 退出 0  
4. 发版时 `run_robot_release_gate.sh` 退出 0 并有证据包  

可选：`opc_autopilot all` + Sim HIL live 作为周节奏联调。

---

## 8. 不会做的事（避免假量产）

- 不自动 `git commit` / `push`  
- 不自动改 `src/**` 业务逻辑  
- 不降低 `gates.yaml` 阈值来「刷绿」  
- 不把失败藏进 warning  

---

*维护：新增可自愈类型时，同步改 `eval_autopilot.py` 的 `triage`/`heal` 与本章 §4。*
