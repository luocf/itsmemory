# 记忆控制权与对话 Agent 测试台

**文档编号：** NM-ROBOT-CTRL-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [17](./17-Robot-MemStone-Plan.md)、[20](./20-Robot-Only-Architecture.md)、[22](./22-Evidence-and-Acceptance.md)、[归档：Memory OS §1.3](../archive/legacy/16-Memory-OS-Fusion-Architecture.md)

---

## 1. 机器人记忆要记什么（种类）

| 种类 | 内容示例 | 存储落点 | 典型寿命 |
|------|----------|----------|----------|
| **空间事实** | 物体在哪、房间拓扑、`LOCATED_IN` | EMU + Entity Graph | 中→长期（可 supersede） |
| **交互偏好** | 灯光/语言/禁止事项 | Profile timeline + SUPERSEDES | 长期（可演化） |
| **任务情景** | 本 mission 对话与事件 | EMU（`session_id`） | 中期（session） |
| **视觉事件** | 看到的物体摘要 | VMU / visual store | 中→长期 |
| **技能/程序** | 可复用任务提示 | SkillStore | 长期（成功强化） |
| **关系/归属** | `OWNED_BY`、多用户角色 | Entity Graph + tenant | 长期 |
| **工作上下文** | 近几轮摘要、当前意图 | Working Memory | 短期 |
| **感知快照** | 当前 RCO 门控后字段 | Perceptual Cache | 极短 |

**不记（边界）：** 原始音视频、关节轨迹、未脱敏传感器流；记忆层不产出 motion（ADR-R01）。

---

## 2. 短 / 中 / 长期（工程映射）

| 层 | 机器人语义 | 模块 | 谁触发写入 | 谁触发召回 |
|----|------------|------|------------|------------|
| **短期** | 当前任务几轮 | Perceptual Cache + Working Memory | 每轮 `ProcessContext` | 中央执行优先用 WM |
| **中期** | 本 Session/Mission | EMU / 对话 / 视觉事件 | Agent 选择「记忆」→ `ProcessContext`；`OnSessionEnd` 固化 | Agent「显式召回」或中央执行隐式 CAR |
| **长期** | 跨天事实/偏好/技能 | SMK、Skill、Profile、Entity Graph | 巩固批处理、supersede、反馈 | CAR + GraphBoost；高置信 Skill 免检索 |

---

## 3. 控制权矩阵（记忆 vs 召回）

| 职责 | 控制方 | 机制 |
|------|--------|------|
| **是否写入记忆** | **对话 Agent / 业务编排** | `remember`；或 `ProcessContext` + `persist_memory=false` 只路由不落库 |
| **写入后如何编码** | **NeuroMem OS** | AttentionGate、EMU/Graph/Profile、强度 |
| **是否显式召回** | **对话 Agent** | `recall=always` → `RetrieveMemory` |
| **隐式是否检索** | **中央执行**（在 `ProcessContext` 内） | `recall=if_needed`（可配 `persist_memory=false`） |
| **怎么检索** | **CAR** | 四路 + RRF；Agent 不拼管线 |
| **用结果做什么** | **Agent / Planner** | 答话、规划；记忆只给建议与片段 |
| **运动执行** | **Planner + 安全层** | 记忆禁止直出 motion |
| **遗忘/清除** | **OS + 合规 API** | Decay、guest TTL、`ClearMemories`（Agent 场景 `13_forget_and_decay`） |

**原则：** Agent 操控「记不记、问不问」；OS 负责「怎么记、怎么忆、怎么忘」。

---

## 4. 自动化对话 Agent 测试台

路径：`benchmarks/robot/automock/dialogue_agent.py`  
场景：`benchmarks/robot/automock/agent_scenarios/*.json`

每轮策略字段：

| 字段 | 取值 | 含义 |
|------|------|------|
| `remember` | bool | true → `ProcessContext` 且 `persist_memory=true` |
| `recall` | `never` / `always` / `if_needed` | `always`→`RetrieveMemory`；`if_needed`→`ProcessContext`（无 remember 时 `persist_memory=false`） |
| `end_session` | bool | 可选 `OnSessionEnd` |

RCO 字段：`persist_memory` / `memory.persist`（C++ `UnifiedContextObject::persistMemory`）。

离线：校验场景 schema + 策略→RPC 映射（不启服务）。  
在线：对 gRPC 执行脚本对话，断言片段命中 / 未写入 / 无 motion。

入口：automock 阶段 `agent_harness`；`./scripts/run_robot_tests.sh offline|live`。

---

## 5. 验收挂钩

| 检查 | 证据 |
|------|------|
| 控制权文档存在 | 本文 |
| 场景 ≥3 且策略合法 | automock `agent_harness` offline |
| `safety_no_motion` | 既有契约 |
| live（可选） | 记→召回命中；不记则检索无该事实 |
