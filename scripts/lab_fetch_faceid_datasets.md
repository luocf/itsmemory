# 实验室：开源 FaceID 数据集拉取清单（人工）

**不要**把人脸原图提交进 iMemStone git。下载到机器本地目录后设置：

```bash
# 单集
export FACEID_DATASET_ROOT=/data/face/<dataset>
export FACEID_DATASET_ID=<id>
./scripts/run_robot_faceid_dataset_probe.sh

# 多集父目录（推荐）→ FACEID_DATASETS.md
export FACEID_DATASETS_ROOT=/data/face
./scripts/run_robot_faceid_inventory.sh
```

> **已选定最优栈（见 [45](../docs/robot/45-Lab-Defaults-Decision.md) / `lab_defaults.json`）：**  
> 主识别 DigiFace 子集 → 辅 LFW → 活体 OULU（备 CelebA-Spoof）→ 公平 RFW。禁止 MS-Celeb。

| 优先级 | ID | 建议本地路径 | 获取方式（复核官网许可） |
|--------|-----|--------------|--------------------------|
| **P0 主** | `digiface1m` | `/data/face/digiface1m` | Microsoft DigiFace-1M（合成脸；先下 1k–10k 子集） |
| **P0 辅** | `lfw` | `/data/face/lfw` | UMass LFW `lfw.tgz` + `pairs.txt` |
| **P0 活体** | `oulu_npu` | `/data/face/oulu_npu` | OULU-NPU 申请后下载 |
| P0 活体备 | `celeba_spoof` | `/data/face/celeba_spoof` | CelebA-Spoof 研究发布页 |
| **P0 公平** | `rfw` | `/data/face/rfw` | RFW 研究发布页 |
| P1 | `ijb_c` | `/data/face/ijb_c` | NIST/IARPA 申请 |

CI / 无外网：只用合成树（无需下载）：

```bash
./scripts/run_robot_faceid_pipeline.sh
```

活体协议（可选）：在数据集根目录放置 `liveness_protocol.json`（可用模板）：

```bash
PYTHONPATH=benchmarks/robot python3 -m itsme_plugins.liveness_harness \
  --write-template /data/face/oulu_npu/liveness_protocol.json
export LIVENESS_DATASET_ROOT=/data/face/oulu_npu
```

公平性 spot-check（可选 RFW）：

```bash
export FAIRNESS_DATASET_ROOT=/data/face/rfw   # 含 fairness_protocol.json
./scripts/run_robot_protocol_sample.sh
```

详见 `docs/robot/31-Open-Datasets-Survey.md` · `docs/robot/39-Protocol-Sample.md` · `docs/robot/34-Software-RC-Freeze.md`。
