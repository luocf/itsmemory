# 实验室：开源 FaceID 数据集拉取

**不要**把人脸原图提交进 iMemStone git。默认落盘：`data/face/`（已 ignore）。

> **最优栈：** DigiFace 主 → LFW 辅 → OULU 活体 → RFW 公平。见 [45](../docs/robot/45-Lab-Defaults-Decision.md)。  
> **一键：** [46](../docs/robot/46-Lab-Bootstrap.md) `./scripts/run_robot_lab_bootstrap.sh --accept-license`

## 自动拉取（推荐）

```bash
# 复核各官网许可后
./scripts/lab_fetch_faceid_datasets.sh --accept-license
# → 尝试下载 LFW；DigiFace/OULU/RFW 用 layout stand-in 占位

export FACEID_DATASETS_ROOT="$(pwd)/data/face"   # 或 /data/face
./scripts/run_robot_faceid_inventory.sh
```

## 手动目录约定

| 优先级 | ID | 建议本地路径 | 获取方式 |
|--------|-----|--------------|----------|
| **P0 主** | `digiface1m` | `$FACEID_DATASETS_ROOT/digiface1m` | Microsoft DigiFace-1M 子集（替换 STAND_IN） |
| **P0 辅** | `lfw` | `$FACEID_DATASETS_ROOT/lfw` | 脚本自动 / UMass `lfw.tgz` + `pairs.txt` |
| **P0 活体** | `oulu_npu` | `$FACEID_DATASETS_ROOT/oulu_npu` | OULU-NPU 申请后下载 |
| **P0 公平** | `rfw` | `$FACEID_DATASETS_ROOT/rfw` | RFW 研究发布页 |

CI / 无外网：合成树即可：

```bash
./scripts/run_robot_faceid_pipeline.sh
```

详见 `docs/robot/31-Open-Datasets-Survey.md` · `docs/robot/46-Lab-Bootstrap.md`。
