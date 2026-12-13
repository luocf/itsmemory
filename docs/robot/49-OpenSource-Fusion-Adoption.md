# 开源记忆思想 → MemStone 落地（Round38）

**文档编号：** NM-ROBOT-FUSION-ADOPT-20261213  
**机器可读：** `benchmarks/robot/datasets/fusion_adoption.json`  
**打印：** `PYTHONPATH=benchmarks/robot/automock python3 -m fusion_adoption --write`  
**原则文档：** [18-OpenSource-Memory-Fusion](./18-OpenSource-Memory-Fusion.md)

---

## 1. 本轮做什么

把文档 18 的「可借鉴」项收成**可测记忆能力**（Agent 场景），而不是再堆基建：

| 开源来源 | 落地场景 | 证明 |
|----------|----------|------|
| ConceptGraphs / Hydra / gbrain 多跳 | `15_spatial_multihop_recall` | 多空间事实分别召回 |
| Voyager / KnowRob | `16_skill_hint_reuse` | 技能提示可复用召回 |
| gbrain consolidate / Letta boundary | `17_mission_end_survive` | Session 结束后关键事实仍在 |
| Graphiti（已有加深） | `14_supersede_chain` | 时序作废 / 最新胜出 |
| Mem0 作用域（已有） | 多用户 / 租户场景 | 隔离不串数据 |
| gbrain 遗忘（已有） | `13_forget_and_decay` | ClearMemories 后不可召 |

---

## 2. 明确不吸收

- Markdown/Git 双写 SoR  
- 默认上云向量库  
- 记忆层直接出关节轨迹  
- 稠密 3D 重建进内核  

---

## 3. 一键

```bash
PYTHONPATH=benchmarks/robot:benchmarks/robot/automock python3 -m dialogue_agent
PYTHONPATH=benchmarks/robot:benchmarks/robot/automock python3 -m fusion_adoption --write
./scripts/run_robot_full_auto_test.sh --skip-live --fast

# Live（需本机 :50051 / neuromem_server）
./scripts/run_robot_agent_live_15_17.sh
# → benchmarks/benchmark_results/robot/agent_live_15_17/AGENT_LIVE_15_17.md

# 进程内门禁（不依赖 gRPC / 沙箱友好）
./scripts/run_robot_memory_capability_verify.sh
# → benchmarks/benchmark_results/robot/memory_capability_verify/
```

---

*维护：改采纳项先改 `fusion_adoption.json`，再改本文与 Agent 场景。*
