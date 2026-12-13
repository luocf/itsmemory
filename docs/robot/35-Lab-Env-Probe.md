# 实验室环境探测（P2 缺口可视化）

**文档编号：** NM-ROBOT-LABENV-20261213  
**关联：** [33 PRD](./33-Robot-Memory-PRD.md) · [30 Runner](./30-Lab-Self-Hosted-Runner.md) · [34 RC Freeze](./34-Software-RC-Freeze.md)

软件 RC 冻结后，用本探测回答：**本机还缺什么才能宣称实验室 live 就绪？**

---

## 1. 一键

```bash
./scripts/run_robot_lab_env_probe.sh
cat benchmarks/benchmark_results/robot/LAB_ENV_REPORT.md
```

评测台：`:8100` → **Lab Env Probe**。

探测**不会**因为缺数据集/runner 而失败（退出码 0）；只报告 ✅/❌。

---

## 2. 覆盖项

| 探测 | 对应 RM |
|------|---------|
| `neuromem_server` / `:50051` | RM-Q12 |
| `libitsme` | RM-E04 |
| `FACEID_DATASET_ROOT` / `LIVENESS_DATASET_ROOT` | RM-E08 |
| `ros2` / `colcon` / bridge 包 | RM-E07 / E02 |
| GHA runner 启发式 / `ROBOT_NIGHTLY_LIVE` | RM-Q11 |
| SOFTWARE_READY / RC_FREEZE 产物 | RM-Q09 |

---

## 3. 与 RC Freeze 关系

| 门禁 | 含义 |
|------|------|
| RC Freeze 绿 | 软件可打标签 |
| Lab Env 全绿 | 实验室 live 路径具备（仍需人工注册 runner 等） |

*维护：新增 P2 依赖时在 `lab_env_probe.py` 加一行检查。*
