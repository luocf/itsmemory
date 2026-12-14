# 开源评测数据集调研（FaceID / 活体 / 家居记忆）

**文档编号：** NM-ROBOT-DATASETS-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [28 FaceID](./28-Itsme-FaceID-Adapter.md)、[25 Automock](./25-Automock-Platform-User-Guide.md)、[17 Plan](./17-Robot-MemStone-Plan.md)

> **原则：** 仓库**不托管**人脸原图/生物特征。CI 只用合成夹具；实验室自备数据集目录，经 `dataset_harness` 只产出 **opaque `face_id`**。  
> 下列许可以公开说明为准，**下载前请复核官网 License / 伦理条款**（尤其名人脸与监控类）。

机器可读目录：`benchmarks/robot/datasets/open_datasets_catalog.json`  
探测脚本：`benchmarks/robot/itsme_plugins/dataset_harness.py`

---

## 1. 与本项目的用法分层

| 层 | 用途 | 进 NeuroMem？ | 进 itsme？ |
|----|------|---------------|-----------|
| **A. 身份协议** | 人↔opaque id 绑定、召回、guest 隔离 | 仅 `face_id` / 称谓 | 可选 |
| **B. 识别精度** | 1:1 / 1:N、跨姿态年龄 | **否** | 是（本地 Gallery） |
| **C. 活体** | `is_live` / 攻击拒绝 | **否**（可记策略事件） | 是 |
| **D. 家居记忆** | 空间/偏好/任务 fixture | 是（文本/结构化事件） | 否 |

---

## 2. 人脸识别 / 验证（开源或研究可申请）

| ID | 数据集 | 规模量级 | 典型协议 | 许可/获取（概览） | 推荐用途 | 优先 |
|----|--------|----------|----------|-------------------|----------|------|
| `lfw` | **LFW** | ~13k 图 / 5.7k 人 | 成对验证 `pairs.txt` | 学术研究常用；官网下载 | 基线 1:1、harness 冒烟 | **P0** |
| `calfw` | **CALFW** | LFW 家系、跨年龄更难 | 成对 | 研究用 | 年龄鲁棒 | P1 |
| `cplfw` | **CPLFW** | LFW 家系、跨姿态更难 | 成对 | 研究用 | 姿态鲁棒 | P1 |
| `agedb` | **AgeDB-30** | 年龄跨度验证 | 成对 | 研究用 | 年龄协议 | P1 |
| `cfp_fp` | **CFP-FP** | 正/侧脸 | 成对 | 研究用 | 大姿态 | P1 |
| `vggface2` | **VGGFace2** | ~3.3M / 9k 人 | 开集识别 | Oxford VGG 研究许可，需注册 | 训练/开集 1:N（itsme 侧） | P1 |
| `casia_webface` | **CASIA-WebFace** | ~0.5M | 识别 | 研究 | 训练补充 | P2 |
| `glint360k` | **Glint360K** | 大规模网页脸 | 识别 | 研究权重/数据条款各异 | 骨干对比（离线） | P2 |
| `webface260m` | **WebFace260M** | 超大规模 | 识别 | 研究申请 | 不进 CI | P3 |
| `ijb_c` | **IJB-C** | 视频/静态混合 | 1:1 / 1:N | NIST/IARPA **需申请** | 工业协议对标 | P1（实验室） |
| `ijb_b` | **IJB-B** | 同上偏旧 | 1:1 / 1:N | 需申请 | 对标历史论文 | P2 |
| `digiface1m` | **DigiFace-1M** | 合成脸 ~1M | 识别 | **相对宽松的合成数据** | 无真人隐私的联调/回归 | **P0（首选本地）** |
| `rfw` | **RFW** | 种族公平子集 | 验证 | 研究 | 公平性抽检 | P2 |

**明确不建议：**

| 数据集 | 原因 |
|--------|------|
| **MS-Celeb-1M** | 已撤回 / 合规与肖像权争议大 |
| 未授权爬取的社交媒体人脸 | 许可与伦理不合规 |
| 把任意识别集 **原图或 embedding 写入 NeuroMem** | 违反 FaceID 硬边界（文档 28） |

---

## 3. 活体 / 抗攻击（itsme `is_live`）

| ID | 数据集 | 攻击类型 | 许可概览 | 优先 |
|----|--------|----------|----------|------|
| `celeba_spoof` | **CelebA-Spoof** | 打印/屏幕/剪纸等 | 研究 | **P0** |
| `oulu_npu` | **OULU-NPU** | 打印/replay，协议清 | 研究申请 | **P0** |
| `casia_fasd` | **CASIA-FASD** | 经典打印/replay | 研究 | P1 |
| `replay_attack` | **Replay-Attack** | 视频回放 | Idiap 研究 | P1 |
| `siw` / `siw_m` | **SiW / SiW-M** | 多材料 | 研究申请 | P1 |
| `wmca` | **WMCA** | 多通道 | 研究 | P2 |

NeuroMem 侧验收：itsme 拒绝非活体时 **不** 产生可持久化的新 `face_id` 绑定（或仅记审计事件，不含生物特征）。

---

## 4. 家居 / 服务机器人记忆（扩展 fixture，非 FaceID）

| ID | 数据集 / 基准 | 用处 | 许可概览 | 优先 |
|----|---------------|------|----------|------|
| ID | 数据集 / 基准 | 用处 | 本仓库状态 | 优先 |
|----|---------------|------|------------|------|
| `alfred` | **ALFRED** | 家居指令→放置事实 | ✅ `opensource_alfred_adapt` | P1 |
| `teach` | **TEACh** | 对话式家务协作 | ✅ `opensource_teach_adapt` | P1 |
| `locomo` | **LoCoMo** | 多轮事实/偏好更新 | ✅ `opensource_locomo_adapt` | P1 |
| `personamem` | **PersonaMem v2** | 9 类个性化时间线 | ✅ `opensource_personamem_adapt` | P1 |
| `ai2thor` | **AI2-THOR** | 室内交互仿真 | ❌ 需仿真桥，非默认 CI | P2 |
| `habitat_mp3d` | **Habitat + Matterport3D** | 导航/场景图 | ❌ 需申请 + 抽取 | P2 |
| `open_x` | **Open X-Embodiment** | 跨机器人操作轨迹 | ❌ 抽指令文本，非默认 | P3 |
| `ego4d` | **Ego4D** | 第一人称长期活动 | ❌ 严格申请 | P3 |

本仓库已有 **合成** 家居 + 机器狗记忆集：`generate_robot_datasets.py`（核心含 `quadruped_patrol_memory`）+ 千级包（5 套 `live_skip`）。[形态指南](./56-Form-Factors-Service-Quadruped-Embodied.md) · [千级评测](./54-Thousand-Scale-Eval.md) · [测试集合](./57-Robot-Test-Suites-and-Methods.md)。开源集用于 **扩语义多样性**，不替换 CI 合成集；人脸集见 §2–3（**不入 git / NeuroMem**）。

---

## 4.1 机器狗 / 四足（记忆评测现实）

| 类型 | 开源现状 | 本仓库用法 |
|------|----------|------------|
| 长期记忆 / 偏好 QA | **基本无**专用 benchmark | 合成 `quadruped_patrol_memory` + Agent 18 |
| 运动 / 步态 bag | Unitree 等社区较多 | **不**作记忆门禁（属运动栈） |
| 导航轨迹 | 部分公开 ROS bag | 可改编为 place 事件（缺口 G12，未默认 CI） |
| 跨本体操作 | Open X 少量四足子集 | 可抽指令文本，需人工改编 |

结论：机器狗记忆验收靠 **自建 RCO 套件**，不要等待「下载即用的机器狗 MemStone 开源集」。

---


## 5. 实验室落地建议（最小路径）

1. **CI / 笔记本：** `./scripts/run_robot_faceid_pipeline.sh`（合成实心 BMP 树，无真人）+ 可选 `native_ctypes`。  
2. **识别回归：** LFW `pairs.txt` → itsme 侧 1:1；结果只记准确率，**id 映射表**用 `face_<hash>`。  
3. **活体：** OULU-NPU 或 CelebA-Spoof 抽 50–100 条协议样本。  
4. **工业对标（可选）：** 申请 IJB-C。  
5. **NeuroMem E2E：** 继续用 Agent `08_faceid_itsme_binding` + opaque 卡；数据集人只提供 id 列表。  
6. **评测台：** `:8100` →「FaceID / 开源集」页；拉取清单见 `scripts/lab_fetch_faceid_datasets.md`。

环境变量：

```bash
# 无外网 / CI
./scripts/run_robot_faceid_pipeline.sh

# 实验室外置开源集
export FACEID_DATASET_ROOT=/data/face/lfw          # identity 子目录或 pairs
export FACEID_DATASET_ID=lfw                      # catalog id
export FACEID_MAX_IDENTITIES=32                   # harness 上限
./scripts/run_robot_faceid_dataset_probe.sh
```

---

## 6. 验收钩子

| 检查 | 含义 |
|------|------|
| `open_datasets_catalog_present` | 目录 JSON 存在且含 face/liveness/robot 三类 |
| `faceid_dataset_harness_ok` | harness 自检（合成树 → opaque cards，无 embedding） |
| `faceid_dataset_probe_optional` | 若设置了 `FACEID_DATASET_ROOT` 则枚举成功，否则 skip=pass |

---

*维护：新增数据集只改 catalog JSON + 本表一行；不要把原始人脸提交进 git。*
