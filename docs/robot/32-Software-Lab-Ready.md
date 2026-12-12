# 软件实验室就绪（无需 GitHub Runner）

**文档编号：** NM-ROBOT-SWREADY-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [21 量产](./21-Production-Readiness.md)、[30 Lab Runner](./30-Lab-Self-Hosted-Runner.md)、[31 数据集](./31-Open-Datasets-Survey.md)

> 本门禁证明：**本机软件交付就绪**（契约、FaceID opaque 管线、ROS mock、证据可归档）。  
> **不**替代 self-hosted runner / 真机 `colcon` / 外置开源人脸集。

---

## 1. 一键

```bash
./scripts/run_robot_software_ready.sh
```

产出：

- `benchmarks/benchmark_results/robot/software_ready/<stamp>/SOFTWARE_READY.md`
- 快捷入口：`…/software_ready/LATEST/`

评测台：`:8100` → **Software Ready**。

---

## 2. 覆盖范围

| 项 | 脚本 / 契约 |
|----|-------------|
| precommit（offline + C++ smoke） | `run_robot_precommit_gate.sh` |
| FaceID 合成管线（opaque only） | `run_robot_faceid_pipeline.sh` |
| FaceID 开源 catalog/harness | `run_robot_faceid_dataset_probe.sh` |
| ROS bridge mock | `run_robot_ros_bridge_mock.sh` |
| `session_id` 一等 / `trip_chain_id` 软废弃 | automock `session_id_public_only` 等 |

---

## 3. 仍需人工 / 实验室

1. 注册 GitHub self-hosted runner（labels: `self-hosted`, `neuromem`）  
2. `ROBOT_NIGHTLY_LIVE=1` + `./scripts/run_robot_nightly_live.sh`  
3. 按 [lab_fetch_faceid_datasets.md](../../scripts/lab_fetch_faceid_datasets.md) 备 DigiFace/LFW/OULU（**勿入库**）  
4. `./scripts/setup_neuromem_ros_ws.sh` + 可选 `colcon build`  
5. 厂商 itsme SDK 替换 `example_vendor_sdk` / 接 `native_ctypes`

---

## 4. `trip_chain_id` 软废弃（Round23）

| 层 | 策略 |
|----|------|
| 对外 RCO / Agent | 只要求 / 只写 `session_id` |
| 存储 / 内部 RPC | 列名可暂留 `trip_chain_id`（双写窗口） |
| 验收 | 构建出的 robot-0.1 JSON **不得**把 `trip_chain_id` 当作客户端必填根字段 |

最终 DROP 列另立项；不阻塞软件实验室绿。

*维护：软件绿了只更新 SOFTWARE_READY；真机绿了再写 LAB_READY / nightly_live。*
