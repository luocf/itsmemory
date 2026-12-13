# 外置 FaceID 多数据集库存（RM-E08）

**文档编号：** NM-ROBOT-FACEINV-20261213  
**关联：** [31 Survey](./31-Open-Datasets-Survey.md) · [33 PRD](./33-Robot-Memory-PRD.md) RM-E08 · [35 Lab Env](./35-Lab-Env-Probe.md)

> 在实验室主机上探测 DigiFace / LFW / OULU 等**目录布局**，产出 `FACEID_DATASETS.md`。  
> **只报路径与 opaque `face_id` 计数**；不把原图 / embedding 写入 NeuroMem 或 git。

---

## 1. 一键

```bash
export FACEID_DATASETS_ROOT=/data/face   # 内含 digiface1m/ lfw/ oulu_npu/ …
# 或单集：
# export FACEID_DATASET_ROOT=/data/face/lfw
# export FACEID_DATASET_ID=lfw
# 可选活体：
# export LIVENESS_DATASET_ROOT=/data/face/oulu_npu

./scripts/run_robot_faceid_inventory.sh
cat benchmarks/benchmark_results/robot/faceid_inventory/LATEST/FACEID_DATASETS.md
```

无外置集时：脚本会用合成 FaceID + `liveness_synthetic` 协议作软证据（**不**等同开源集回归）。

评测台：`:8100` → **FaceID Inventory**。

---

## 2. 环境变量

| 变量 | 含义 |
|------|------|
| `FACEID_DATASET_ROOT` | 单个数据集根目录 |
| `FACEID_DATASET_ID` | 可选 id（`lfw` / `digiface1m` …） |
| `FACEID_DATASETS_ROOT` | 多集父目录（优先扫描 P0 子目录名） |
| `FACEID_DATASET_PARENT` | `FACEID_DATASETS_ROOT` 别名 |
| `LIVENESS_DATASET_ROOT` | 含 `liveness_protocol.json` 的活体根 |

拉取清单：[`scripts/lab_fetch_faceid_datasets.md`](../../scripts/lab_fetch_faceid_datasets.md)。

---

## 3. 产物

| 路径 | 内容 |
|------|------|
| `benchmark_results/robot/FACEID_DATASETS.md` | 人类可读库存 |
| `faceid_inventory/LATEST/` | 归档 JSON + MD |
| automock `faceid_inventory_ok` | 契约绿（至少合成或外置可探测） |

---

## 4. 与 Lab Env

`lab_env_probe` 会显示：

- 外置根 / 合成 stand-in  
- 活体根 / 合成协议  
- `faceid_inventory_artifact`

Software RC **不要求**外置 DigiFace/LFW；外置命中后 Eval FaceID 页对应 `open_*` 用例会标 pass。

*维护：新增 P0 目录名时改 `faceid_inventory.P0_FACE_IDS`。*
