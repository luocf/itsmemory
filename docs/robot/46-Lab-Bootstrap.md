# 实验室后续任务一键自动化（Lab Bootstrap）

**文档编号：** NM-ROBOT-BOOTSTRAP-20261213  
**入口：** `./scripts/run_robot_lab_bootstrap.sh`  
**产物：** `benchmarks/benchmark_results/robot/LAB_BOOTSTRAP.md`

---

## 1. 自动完成什么

| 步骤 | 脚本/模块 | 说明 |
|------|-----------|------|
| 应用默认 | `lab_apply_defaults.sh` | `NEUROMEM_ITSME_BACKEND=native_ctypes`；数据集根目录 |
| 数据集 | `lab_fetch` / `lab_fetch_faceid_datasets.sh` | LFW 可网拉（需 `--accept-license`）；DigiFace/OULU/RFW → layout stand-in |
| itsme dylib | `build_itsme_native_dylib.sh` | 有静态库则编；否则 soft skip |
| ROS ws | `setup_neuromem_ros_ws.sh` | 有 colcon 则真编译；否则仅 symlink layout |
| 库存/探测 | inventory + lab_env_probe | 指向 `FACEID_DATASETS_ROOT` |
| 全量门禁 | `run_robot_full_auto_test.sh --skip-live` | 软件硬门禁 |
| DROP | **不执行** | 与 `lab_defaults.json` 一致 |

人脸原图写入 `data/face/`（已 gitignore），**永不入库**。

---

## 2. 用法

```bash
# 软件侧尽量做完（stand-in + full_auto）
./scripts/run_robot_lab_bootstrap.sh

# 同时尝试下载 LFW（你已复核官网许可）
./scripts/run_robot_lab_bootstrap.sh --accept-license

# 仅准备环境，不跑全量
./scripts/run_robot_lab_bootstrap.sh --skip-full-auto
```

单独拉数：

```bash
./scripts/lab_fetch_faceid_datasets.sh --accept-license
# 或仅 LFW
./scripts/lab_fetch_faceid_datasets.sh --accept-license --lfw-only
```

---

## 3. 仍需人工（报告里也会列）

1. **Self-hosted L5** — GitHub 注册 runner（`self-hosted,neuromem`）+ `ROBOT_NIGHTLY_LIVE=1`
2. **许可 DigiFace / OULU / RFW 真集** — 替换 `data/face/{digiface1m,oulu_npu,rfw}` 下的 stand-in
3. **真机 ROS2+colcon** — 无 colcon 时本机只做 layout
4. **DROP `trip_chain_id`** — 策略暂缓，勿在本轮执行

---

*维护：改拉取策略先改 `fetch_manifest.json`；改默认栈先改 `lab_defaults.json`。*
