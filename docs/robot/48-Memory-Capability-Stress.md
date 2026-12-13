# 记忆能力加深：跨 Session / 遗忘 / Supersede 链

**文档编号：** NM-ROBOT-MEMCAP-20261213  
**入口：** Agent 场景 `12`–`14` + `dialogue_agent.py`  
**证明：** `PYTHONPATH=benchmarks/robot/automock python3 -m dialogue_agent`（offline）；live 走 automock `--live`

---

## 1. 三项能力（按序）

| # | 场景 | 证明什么 | 不证明什么 |
|---|------|----------|------------|
| 1 | `12_cross_session_recall_stress` | 跨 Session 后空间事实与多偏好仍可分别召回；干扰写入不阻断目标 | 开放域语义泛化 |
| 2 | `13_forget_and_decay` | Agent 触发 `ClearMemories` 后旧事实不可再召回；可再写入新事实 | 生物衰减曲线标定 |
| 3 | `14_supersede_chain` | 同一物体/偏好连续三次更新后召回最新，且不回退旧位置 | 图数据库 SUPERSEDES 边可视化 |

Harness 扩展：`policy.start_session` / `end_session` / `clear_memories`；turn 级 `session_id`；`expect.absent` 支持列表；`contains_all` / `empty_recall`。

---

## 2. 一键

```bash
# offline（契约 + RPC 编排）
PYTHONPATH=benchmarks/robot:benchmarks/robot/automock python3 -m dialogue_agent

# 全量软件门禁
./scripts/run_robot_full_auto_test.sh --skip-live --fast
```

---

## 3. 与 PRD

覆盖故事：`cross_session_stress` / `forget_decay` / `supersede_chain`（见 `prd_story_coverage.json`）。  
RM 映射：RM-M01/M02/M03、RM-S02/S04/S05。  
开源融合续作：[49](./49-OpenSource-Fusion-Adoption.md)（Agent 15–17）。

---

*维护：新增能力场景时同步更新 `agent_scenarios_present` 下限与 RM 故事表。*
