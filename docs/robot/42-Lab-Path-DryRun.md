# 实验室路径 Dry-Run（可自动化）

**文档编号：** NM-ROBOT-LABDRY-20261213  
**关联：** [30 Runner](./30-Lab-Self-Hosted-Runner.md) · [38 Inventory](./38-FaceID-Dataset-Inventory.md) · [41 Effectiveness](./41-Memory-Effectiveness.md)

> 在**没有**真 DigiFace / self-hosted runner 时，用布局夹具跑通实验室脚本链，并进 automock。  
> 真数据到位后：同一目录名 + 同一命令，无需改测试。

---

## 1. 一键

```bash
./scripts/run_robot_lab_path_dryrun.sh
cat benchmarks/benchmark_results/robot/lab_path_dryrun/LATEST/LAB_PATH_DRYRUN.md
```

覆盖：

1. 生成 `benchmarks/robot/datasets/layout_fixtures/{digiface1m,lfw,oulu_npu,celeba_spoof,rfw}`  
2. `FACEID_DATASETS_ROOT` 库存 → `external_open_set`  
3. OULU 活体 + RFW 公平性抽样  
4. `nightly_live DRY_RUN=1` 前置检查  
5. ROS ament / vendor SDK 文件存在性  

评测台：`:8100` → **Lab Path DryRun**。

---

## 2. 与真实实验室的关系

| Dry-run | 真实实验室 |
|---------|------------|
| 布局夹具（占位图） | 许可下载的 DigiFace/LFW/… |
| `DRY_RUN=1` nightly_live | `ROBOT_NIGHTLY_LIVE=1` 全量 live |
| setup.py 存在 | 真机 `colcon build` |

---

## 3. 自动化门禁

- automock：`lab_path_dryrun_ok`  
- precommit：随 offline automock  
- 命令：`./scripts/run_robot_lab_path_dryrun.sh` 退出 0  

*维护：新增 P0 数据集目录名时同步 `generate_faceid_layout_fixtures.py` 与 inventory P0 列表。*
