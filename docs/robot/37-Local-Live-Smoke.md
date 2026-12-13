# 本地 Live Smoke（无 Self-hosted Runner）

**文档编号：** NM-ROBOT-LIVESMOKE-20261213  
**关联：** [33 PRD](./33-Robot-Memory-PRD.md) RM-Q12 · [30 Runner](./30-Lab-Self-Hosted-Runner.md) · [35 Lab Env](./35-Lab-Env-Probe.md)

> 在开发机已有 `neuromem_server` / `:50051` 时，用本门禁拿到 **live E2E 软证据**。  
> **不替代** `run_robot_nightly_live.sh`（仍需 self-hosted + `ROBOT_NIGHTLY_LIVE`）。

---

## 1. 一键

```bash
./scripts/run_robot_live_smoke.sh
cat benchmarks/benchmark_results/robot/live_smoke/LATEST/LIVE_SMOKE.md
```

行为：

1. 跑 FaceID 合成管线（卫生检查）  
2. 复用已有 `:50051`，否则拉起本地 `neuromem_server`  
3. `automock --live`  
4. 归档 `LIVE_SMOKE.md`

评测台：`:8100` → **Live Smoke**。

---

## 2. 与 Nightly LIVE 区别

| | Live Smoke | Nightly LIVE |
|--|------------|--------------|
| Runner | 不需要 | self-hosted |
| OPC all | 否 | 是 |
| 用途 | 开发机快速验证 RM-Q12 | 实验室常驻证据 RM-Q11 |

---

## 3. 验收

- `LIVE_SMOKE.md` 中 `STATUS: SOFTWARE LIVE SMOKE PASS`  
- `live_mean_score` 满足 `gates.yaml` live 阈值（通常 ≥0.70）  
