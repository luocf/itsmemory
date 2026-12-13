# CI / RC 硬化（Round33）

**文档编号：** NM-ROBOT-CI-20261213  
**关联：** [34 RC Freeze](./34-Software-RC-Freeze.md) · [42 Lab Dry-Run](./42-Lab-Path-DryRun.md) · [41 Effectiveness](./41-Memory-Effectiveness.md)

> 把 Round28–32 产物全部纳入 **GitHub Actions** 与 **RC Freeze**，本地可用一键镜像。

---

## 1. 本地一键（镜像 CI 软件作业）

```bash
./scripts/run_robot_ci_local.sh
cat benchmarks/benchmark_results/robot/ci_local/LATEST/CI_LOCAL.md
```

包含：automock offline · FaceID 管线 · lab-path dry-run · ROS mock · `nightly_live DRY_RUN` · EFFECTIVENESS。

评测台：`:8100` → **CI Local**。

---

## 2. GitHub Actions（`robot-memstone.yml`）

| Job | 何时 | 内容 |
|-----|------|------|
| `robot-automock-offline` | PR/push | automock + FaceID + **lab-path dry-run**；上传 EFFECTIVENESS / LAB_PATH 等 |
| `robot-cpp-smoke` | PR/push | C++ 冒烟 |
| `robot-ros-bridge-mock` | PR/push | ROS mock |
| `robot-nightly-live-dryrun` | PR/push | `DRY_RUN=1` 前置检查（ubuntu） |
| `robot-nightly-offline` | schedule / dispatch | 完整 nightly |
| `robot-nightly-live` | schedule + `ROBOT_NIGHTLY_LIVE=1` | **self-hosted** 真 live |

---

## 3. RC Freeze 增量契约

除原 P0 外，冻结时还要求：

- `lab_path_dryrun_ok` / `lab_path_external_open_set`
- `protocol_sample_ok`
- `trip_chain_dual_write_audit_ok`
- `effectiveness_doc` / Agent ≥11

```bash
./scripts/run_robot_rc_freeze.sh
```

*维护：新增软件门禁键时同步本表、workflow artifact 列表与 `run_robot_ci_local.sh`。*
