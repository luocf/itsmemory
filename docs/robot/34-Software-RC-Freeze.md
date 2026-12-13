# 软件发版冻结（RC Freeze）

**文档编号：** NM-ROBOT-RC-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [33 PRD](./33-Robot-Memory-PRD.md) · [32 Software Ready](./32-Software-Lab-Ready.md) · [21 量产](./21-Production-Readiness.md)

> **口径：** RC Freeze = 本分支 **软件交付可打标签**（RM-P0 绿 + 证据可复核）。  
> **主战场：** macOS 调试 + 自动化自测/评测（[53](./53-Mac-to-Orin-Migration.md)）。  
> **不含：** Orin 整机、self-hosted GHA、外置人脸集、colcon 真机、厂商 SDK。

---

## 1. 一键

```bash
./scripts/run_robot_rc_freeze.sh
```

产出：`benchmarks/benchmark_results/robot/rc_freeze/LATEST/RC_FREEZE.md`

评测台：`:8100` → **RC Freeze**。

---

## 2. 冻结检查清单

| # | 检查 | 证据 |
|---|------|------|
| 1 | Software Ready 绿 | `SOFTWARE_READY` |
| 2 | PRD 存在且故事覆盖 | `prd_story_coverage_ok` |
| 3 | RM 验收矩阵无 P0 gap | `RM_ACCEPTANCE.md` |
| 4 | Agent ≥11 / HIL ≥4 | automock harness |
| 5 | FaceID 合成管线 | `faceid_pipeline_ok` |
| 6 | Lab-path 布局夹具 dry-run | `lab_path_dryrun_ok` |
| 7 | protocol sample + trip 双写审计 | `protocol_sample_ok` / `trip_chain_dual_write_audit_ok` |
| 8 | CI 硬化文档 / workflow | [43](./43-CI-and-RC-Hardening.md) |
| 9 | Release 资产可归档 | `run_robot_release_gate.sh`（本脚本可 `--with-release`） |

打标签建议：

```bash
git tag -a robot-rc-$(date -u +%Y%m%d) -m "Robot MemStone software RC"
```

---

## 3. 冻结后变更策略

- **允许：** 文档笔误、实验室脚本、P2/P3 脚手架  
- **需解冻评审：** 改 RCO schema、租户、FaceID 边界、safety_no_motion、P0 契约键  

*维护：RC 通过只更新 RC_FREEZE；真机绿另写 LAB_READY / nightly_live。*
