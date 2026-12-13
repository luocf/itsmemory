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
3. `RetrieveMemory` 在填充时间戳与时间衰减之后、同题分组排序之前调用  

仍保留时间戳同题分组（CJK overlap）；降权覆盖「同题字符差异大」的移位场景。

## 3. 验证

```bash
cmake --build build --target test_entity_graph_store test_fusion_ranker_graph -j
./build/test/test_entity_graph_store
./build/test/test_fusion_ranker_graph
```

Agent：`14_supersede_chain`（live 时更易命中最新）。

---

*维护：改降权系数时同步单测期望。*
