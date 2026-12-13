# trip_chain 双写审计（迁移步骤 1）

**文档编号：** NM-ROBOT-TRIPAUDIT-20261213  
**关联：** [36 Migration](./36-TripChain-Migration-Notes.md) · [33 PRD](./33-Robot-Memory-PRD.md) RM-C03

> **本轮只做静态审计，不执行 DROP。**  
> 确认 emu / visual / conversation 写路径仍双写 `session_id` + `trip_chain_id`，并保留回填 trigger。

---

## 1. 一键

```bash
PYTHONPATH=benchmarks/robot/automock \
  benchmarks/.venv/bin/python -m trip_chain_audit --write
cat benchmarks/benchmark_results/robot/TRIP_CHAIN_AUDIT.md
```

automock / software_ready / release 会自动跑并要求 `trip_chain_dual_write_audit_ok`。

---

## 2. 检查项摘要

| 类 | 期望 |
|----|------|
| 三存储 INSERT | 列清单含 `trip_chain_id` 与 `session_id` |
| 读路径 | `COALESCE(NULLIF(session_id,''), trip_chain_id)` |
| emu trigger | `emu_session_id_ai` / `au` |
| 对外契约 | `session_id_public_only` |
| DROP | **尚未**执行（`trip_chain_id TEXT` 仍在） |

---

## 3. 与 36 号文档步骤

| 步骤 | 状态 |
|------|------|
| 1 审计双写 | ✅ Round30 `trip_chain_audit` |
| 2–4 只读切换 / 停写 / 观察 | 未做 |
| 5 DROP | 禁止在本审计中执行 |

*维护：改存储 schema 后务必重跑审计；DROP 专项另开 Round。*
