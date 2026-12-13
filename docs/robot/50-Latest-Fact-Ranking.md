# 最新事实排序（SUPERSEDES 降权）

**文档编号：** NM-ROBOT-LATEST-RANK-20261213  
**Round：** 39  
**开源对照：** Graphiti `invalid_at` / SUPERSEDES → CAR 融合降权

---

## 1. 问题

位置/偏好更新后，图谱已写 `SUPERSEDES`，但关键词/向量通道仍可能把**旧 EMU**排在前面（「钥匙在玄关」盖过「钥匙在卧室」）。

## 2. 做法

1. `EntityGraphStore::listSupersededEmuIds(user)`：查出所有 `supersedes` 边的目标 EMU_REF  
2. `FusionRanker::applySupersedeDemotion`：对命中集合乘以 `0.08`  
3. **Drop**：SUPERSEDES 目标从活跃召回结果中移除（避免 top-K 仍泄漏旧文案）  
4. 同题 CJK 分组后**每组只保留最新一条**（偏好演化无图边时同样生效）  

`RetrieveMemory` 在时间衰减之后、截断 `maxResults` 之前完成上述步骤。

## 3. 验证

```bash
cmake --build build --target test_entity_graph_store test_fusion_ranker_graph -j
./build/test/test_entity_graph_store
./build/test/test_fusion_ranker_graph
```

Agent：`14_supersede_chain`（live；`absent_scope=top1` 只约束活跃第一条，避免 top-K 残影误杀）。

进程内：`RobotMemoryCapabilityServiceTest.SupersedeLatestFactWins`（见 [51-InProcess-Memory-Capability-Gate](./51-InProcess-Memory-Capability-Gate.md)）。

本机 live 前请用新二进制：`cmake --build build --target neuromem_server -j && ./scripts/run_robot_restart_server.sh --fresh`。

---

*维护：改降权系数时同步单测期望。*
