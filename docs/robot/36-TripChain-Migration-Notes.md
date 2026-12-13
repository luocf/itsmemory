# trip_chain_id → session_id 存储迁移备忘（P3）

**状态：** 未执行 DROP；Round23 已完成**对外软废弃**。  
**Round35 决策：** **暂不 DROP**（`lab_defaults.json` → `execute_drop_now: false`），保持双写。见 [45](./45-Lab-Defaults-Decision.md)。  
**关联：** [33 PRD](./33-Robot-Memory-PRD.md) RM-C03 · [20 架构](./20-Robot-Only-Architecture.md) ADR-R03′

---

## 当前状态

| 层 | 行为 |
|----|------|
| 对外 RCO / Agent | 只使用 `session_id`；契约禁止必填 `trip_chain_id` |
| SQLite（emu / visual / conversation） | 列 `trip_chain_id` 仍在；另有 `session_id` 双写 / 回填 |
| 视图 / 索引 | `*_by_session` / `idx_*_session_id` 已存在别名路径 |

---

## 建议迁移步骤（未来专项）

1. **审计：** 全仓库写路径是否仍只写 `trip_chain_id`（应双写）。 → ✅ Round30 [`trip_chain_audit`](./40-TripChain-DualWrite-Audit.md) / `TRIP_CHAIN_AUDIT.md`  
2. **只读切换：** 查询优先 `COALESCE(session_id, trip_chain_id)`（多处已有）。  
3. **停写旧列：** 新写入仅 `session_id`，旧列用 trigger 镜像一版（可回滚）。  
4. **观察窗口：** ≥1 个发版周期无回滚需求。  
5. **DROP：** `ALTER TABLE … DROP COLUMN trip_chain_id`（SQLite 需表重建）；同步 proto/客户端兼容。  
6. **门禁：** 新增 `trip_chain_id_column_dropped` 契约后方可关 RM backlog。

**禁止：** 在未完成双写审计前直接 DROP。

---

## 验收（迁移完成后）

- automock：`session_id_public_only` 仍绿  
- 导出 JSON 仅含 `session_id`  
- 旧库升级脚本幂等  
