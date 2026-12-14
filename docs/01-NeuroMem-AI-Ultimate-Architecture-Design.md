# NeuroMem-AI Ultimate：座舱具身记忆操作系统 — 架构设计方案

**文档编号：** NM-AI-ULT-AD-20260216  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**密级：** 内部公开  
**发布日期：** 2026年2月16日  
**版本：** v2.0（2026-02-17 更新：全模态记忆系统 + 视觉记忆 Recall + 基础记忆交互）  

> ### 本分支（`feature/robot-memstone`）读者请注意
>
> 本文仍是 **座舱 / 行程** 历史总设计。  
> **现行产品口径**（家用/服务机器人 · 机器狗 · 具身）请改读：
>
> - [robot/README.md](./robot/README.md) — 文档入口  
> - [robot/56-Form-Factors-Service-Quadruped-Embodied.md](./robot/56-Form-Factors-Service-Quadruped-Embodied.md) — 形态指南  
> - [robot/20-Robot-Only-Architecture.md](./robot/20-Robot-Only-Architecture.md) — 机器人-only 架构  
> - [robot/33-Robot-Memory-PRD.md](./robot/33-Robot-Memory-PRD.md) — 需求 SoT  
>
> 下文可作 **EMU / 认知科学 / 内核机制** 参考；不要把「行程 / 座舱 Agent」当作本分支验收标准。

---

## 设计哲学

> **"记忆即身份，情境即触发，遗忘即进化，隐私即尊严。"**

本方案融合人类认知神经科学（Atkinson-Shiffrin 三层模型、Baddeley 工作记忆模型、记忆印迹 Engram 理论）与座舱工程实践，从 NeuroMem-AI 2.0 → 3.0 → 4.0 → 4.1 → 5.0 → 7.0 的完整演进脉络中萃取经过验证的核心机制，剔除过度设计，形成一套**理论优雅、工程极简、车规就绪**的终极架构。

### 架构演进与外部 Memory OS 对齐（2026-05）

在保持「EMU 印迹 + 合规」主骨架不变的前提下，吸收业界 Memory OS（如 [gbrain](https://github.com/garrytan/gbrain)）的**混合检索、实体图谱、时间线事实、巩固闭环**等思想，形成可落地的融合路线图。图示（C4、时序图、流程图、ADR）与实现状态见：

- **[16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md)**（v1.1：**P0–P3 已落地**；§1.3 理论→模块→代码锚点）
- **[ARCHITECTURE_SOURCE_OF_TRUTH.md](./ARCHITECTURE_SOURCE_OF_TRUTH.md)**（文档索引 + 实现基线）
- 机器人域对照与证据：[robot/18](./robot/18-OpenSource-Memory-Fusion.md)、[robot/22](./robot/22-Evidence-and-Acceptance.md)

---

## 第一章 设计背景与核心洞察

### 1.1 行业痛点：座舱 Agent 的"失忆症"

| 痛点 | 现有方案局限 | NeuroMem-AI Ultimate 解法 |
|------|------------|--------------------------|
| **上下文窗口限制** | 会话结束即清空，无法跨行程理解用户 | 记忆印迹生命周期：痕迹→巩固→回忆，跨行程连续记忆 |
| **记忆静态存储** | RAG 仅"临时查资料"，无演化能力 | 动态记忆重组：EMU→SMK→技能原型，自动泛化经验 |
| **算力成本高** | 全上下文模型 token 消耗大 | 重建式回忆：按需组合"必要且充分"上下文，平均<200 tokens |
| **个性化薄弱** | 无长期用户画像演进 | 语义巩固阶段持续更新画像，技能原型自动提升 |
| **隐私风险** | 原始数据上传云端 | 端侧加密存储，仅接收结构化脱敏上下文，零原始数据 |
| **偏好丢失** | 行程结束即遗忘临时偏好 | 行程固化机制：下电前静默写入关键记忆 |
| **多模态感知断裂** | 仅处理语音文本，视觉/触屏信息丢失 | 全模态记忆系统：对话+视觉+个人信息+关系+事件统一存储与检索 |
| **人物关系缺失** | 无法识别"我老婆""我儿子"等关系指代 | 人物关系记忆 + FaceID 绑定：对话提取关系 + 视觉关联人脸 |
| **视觉记忆空白** | 车内外视觉事件无法回溯查询 | 视觉记忆 Recall：物品追踪、儿童监控、停车/红绿灯回溯 |

### 1.2 理论根基：人类记忆机制的工程映射

#### 1.2.1 Atkinson-Shiffrin 三层模型映射

| 人类记忆层次 | 神经基础 | NeuroMem 模块 | 工程实现 |
|------------|---------|-------------|---------|
| **感觉记忆** | 感觉皮层（枕叶/颞叶） | 感知缓存（Perceptual Cache） | UCO 快照，保留最近1条完整+3条摘要，注意力门控过滤 |
| **短时/工作记忆** | 前额叶皮层（PFC） | 工作记忆（Working Memory） | 多尺度摘要+情绪标签+中央执行模拟器 |
| **长时记忆 — 语义** | 颞叶、前额叶 | 语义记忆图 | 车辆手册、POI 知识、事实规则 |
| **长时记忆 — 情景** | 海马体 | 情景记忆图（EMU 图谱） | 行程事件+多维情境锚点+记忆强度 |
| **长时记忆 — 程序性** | 基底神经节、小脑 | 技能原型库 | 情境→动作映射，成功率/强度驱动 |
| **情绪记忆增强** | 杏仁核 | 情绪增强编码 | frustrated 时初始强度+0.1 |

#### 1.2.2 记忆印迹（Engram）理论转化

| 生物记忆机制 | 认知科学描述 | NeuroMem 座舱转化 |
|------------|------------|------------------|
| **情景痕迹形成** | 海马体编码新事件为神经印迹 | **事件记忆单元（EMU）**：多模态 UCO → 结构化事件单元，含时间戳、行程链、情境指纹 |
| **语义巩固** | 睡眠中海马体→新皮层的记忆转移 | **场景记忆库（SMK）**：聚合 EMU → "通勤场景""家庭出游场景"，动态更新用户画像 |
| **重建式回忆** | 前额叶根据线索重组记忆片段 | **情境感知检索（CAR）**：按当前任务组合必要记忆片段，降低 token 消耗 |
| **艾宾浩斯遗忘** | 记忆随时间指数衰减 | **遗忘管理引擎**：时间衰减+价值评估+合规清除 |
| **情绪增强** | 杏仁核增强情绪相关记忆编码 | **情绪增强编码**：高情绪事件初始强度提升 |

#### 1.2.3 具身记忆核心特征

| 特征 | 说明 | 座舱实现 |
|------|------|---------|
| **情境绑定** | 记忆与时空、环境、身体状态绑定 | 每条 EMU 绑定完整情境指纹（时间/位置/温度/乘客/情绪） |
| **行动导向** | 记忆服务于下一步行动 | 每条记忆关联可执行动作（如 `set_ac_temp(22)`） |
| **感知-运动闭环** | 记忆在"感知→决策→行动→反馈"中不断更新 | 用户反馈（`user_accepted`）驱动强度更新和技能提升 |

### 1.3 各版本精华萃取与局限诊断

| 版本 | 保留的精华 | 剔除的冗余 | 剔除原因 |
|------|----------|----------|---------|
| **2.0** | 技能原型库、认知卸载、在线整合引擎 | 协作记忆（多Agent）、社会画像 | 座舱场景为单 Agent 主导，多 Agent 协作过早引入 |
| **3.0** | 元记忆层（置信度）、架构可插拔接口 | 多模态锚点层（CLIP 依赖）、架构演化控制器 | CLIP 在车规端侧不现实；架构演化增加运维复杂度 |
| **4.0** | 座舱场景用例驱动、安全控制器 | 隐含的数据采集逻辑 | 与 4.1 的零感知依赖原则冲突 |
| **4.1** | UCO 标准化输入、零感知依赖、OEM 适配层 | — | 缺乏记忆演化能力，作为基座保留 |
| **5.0** | 人类记忆层次映射、轻量具身实现 | — | 理论与工程的首次对齐，完整保留 |
| **5.0 增强** | 行程固化、三路融合检索、智能修剪、可审计文件体系 | — | 工程韧性的关键补充 |
| **7.0** | 记忆印迹三阶段、记忆强度状态机、DBSCAN 重组、端云协同 | 云侧记忆挖掘（初期不必要） | 端侧优先，云侧作为可选增强 |

---

## 第二章 整体架构设计

### 2.1 架构总览：三层四引擎一总线

```
┌─────────────────────────────────────────────────────────────────────┐
│                      NeuroMem-AI Ultimate                           │
│                                                                     │
│  ┌────────────────────── 输入边界 ──────────────────────┐           │
│  │            Unified Context Object (UCO v3.1)         │           │
│  │  语音意图 │ 时空环境 │ 座舱状态 │ 情感状态 │ 交互历史   │           │
│  │  对话轮次 │ 视觉感知 │ 实体提取 │ 乘客详情 │ FaceID    │           │
│  └──────────────────────────────────────────────────────┘           │
│                              │                                      │
│                              ▼                                      │
│  ┌────────────────────── 感知层 ────────────────────────┐           │
│  │  感知缓存（Perceptual Cache）                          │           │
│  │  • UCO 快照（保留最近1条完整 + 3条摘要）                 │           │
│  │  • 注意力门控：基于当前任务过滤无关字段                    │           │
│  │  • 噪声修剪器：抑制传感器瞬时抖动                        │           │
│  └─────────────────────────┬────────────────────────────┘           │
│                              │                                      │
│                              ▼                                      │
│  ┌────────────────────── 工作层 ────────────────────────┐           │
│  │  工作记忆（Working Memory）                            │           │
│  │  • 当前任务上下文 + 情绪标签                             │           │
│  │  • 多尺度摘要：1轮完整 / 5轮关键事件 / 1小时主题          │           │
│  │  • 中央执行模拟器：决策路由                               │           │
│  │    ┌─────────────────────────────────────────┐        │           │
│  │    │ if 技能原型命中(置信度>0.9):               │        │           │
│  │    │     → 直接执行（免检索快速通道）             │        │           │
│  │    │ elif 需要检索:                            │        │           │
│  │    │     → 触发 CAR 混合检索引擎                │        │           │
│  │    │ elif 知识类问题:                           │        │           │
│  │    │     → 认知卸载（查车辆手册/FAQ）             │        │           │
│  │    └─────────────────────────────────────────┘        │           │
│  └─────────────────────────┬────────────────────────────┘           │
│                              │                                      │
│                 ┌────────────┼────────────┐                         │
│                 ▼            ▼            ▼                         │
│  ┌────────── 长时记忆层（LTM）──────────────────────────┐           │
│  │                                                      │           │
│  │  ┌────────────┐  ┌────────────┐  ┌────────────────┐  │           │
│  │  │  语义记忆    │  │  情景记忆    │  │  程序性记忆      │  │           │
│  │  │ (事实知识)   │  │ (EMU 图谱)  │  │ (技能原型库)    │  │           │
│  │  │ 车辆手册     │  │ 行程事件     │  │ 情境→动作       │  │           │
│  │  │ POI 知识    │  │ 多维锚点     │  │ 成功率/强度     │  │           │
│  │  └────────────┘  └──────┬─────┘  └────────────────┘  │           │
│  │                         │                             │           │
│  │  ┌──────────────────────┼──────────────────────────┐  │           │
│  │  │         v3.1 全模态记忆扩展层                      │  │           │
│  │  │                      │                          │  │           │
│  │  │  ┌──────────┐ ┌──────┴─────┐ ┌──────────────┐  │  │           │
│  │  │  │ 对话记忆   │ │ 视觉记忆    │ │ 个人信息记忆   │  │  │           │
│  │  │  │ 短期历史   │ │ 车内物品    │ │ 姓名/年龄     │  │  │           │
│  │  │  │ 长期纪要   │ │ 儿童活动    │ │ 职业/爱好     │  │  │           │
│  │  │  │ FTS5 索引  │ │ 停车/交通   │ │ FaceID 绑定  │  │  │           │
│  │  │  └──────────┘ └────────────┘ └──────────────┘  │  │           │
│  │  └────────────────────────────────────────────────┘  │           │
│  │                         │                             │           │
│  │                ┌────────┴────────┐                    │           │
│  │                ▼                 ▼                    │           │
│  │  ┌──────────────────┐  ┌──────────────────┐          │           │
│  │  │  场景记忆库 (SMK)  │  │  用户画像          │          │           │
│  │  │  通勤/出游/接送    │  │  偏好/关系/习惯     │          │           │
│  │  └──────────────────┘  └──────────────────┘          │           │
│  └──────────────────────────────────────────────────────┘           │
│                              │                                      │
│  ┌────────────────────── 四大引擎 ──────────────────────┐           │
│  │                                                      │           │
│  │  🔄 记忆印迹生命周期引擎    🔍 混合检索引擎 (CAR)        │           │
│  │     EMU→SMK→技能原型         指纹+关键词+向量            │           │
│  │     状态机驱动                动态权重融合                │           │
│  │                                                      │           │
│  │  🧹 遗忘管理引擎            🧠 元记忆引擎               │           │
│  │     艾宾浩斯+价值评估          置信度评估+证据溯源         │           │
│  │     主动抑制+合规清除          冲突检测+可解释输出         │           │
│  └──────────────────────────────────────────────────────┘           │
│                              │                                      │
│  ┌────────────────────── 安全总线 ──────────────────────┐           │
│  │  隐私控制器 │ 行程固化器 │ 可审计存储 │ 合规 API         │           │
│  └──────────────────────────────────────────────────────┘           │
│                              │                                      │
│                              ▼                                      │
│  ┌────────────────────── 输出 ──────────────────────────┐           │
│  │  SuggestedAction + Confidence + Explanation           │           │
│  └──────────────────────────────────────────────────────┘           │
└─────────────────────────────────────────────────────────────────────┘
```

### 2.2 设计原则

| 原则 | 说明 | 约束 |
|------|------|------|
| **纯上下文输入** | 所有输入为标准化 UCO JSON，不含原始音视频/日志 | 零感知依赖 |
| **零感知依赖** | 不调用摄像头、麦克风、CAN 总线 | 仅接收结构化数据 |
| **插件式适配** | 支持不同 OEM 的上下文格式转换 | OEM Adapter SDK |
| **状态完全由上下文驱动** | 无内部隐式状态假设 | UCO 驱动一切 |
| **车规优先** | 所有模块满足 ASIL-B 功能安全要求 | ISO 26262 |
| **隐私内生** | 记忆文件加密存储，用户可控清除 | GDPR/CCPA/个保法 |
| **资源克制** | RAM<95MB，检索延迟<50ms | 端侧部署约束 |

### 2.3 外部依赖清单（清晰边界）

NeuroMem-AI Ultimate 仅依赖以下外部输入，不采集任何原始数据：

| 依赖类型 | UCO 字段 | 来源系统 | 说明 |
|---------|---------|---------|------|
| 用户意图 | `intent.raw_text`, `intent.parsed_action` | ASR/NLU 引擎 | 语音转文本后的意图+预分类 |
| 时间上下文 | `timestamp`, `environment.time_of_day`, `environment.day_of_week` | 系统时钟 | 标准化时间分桶 |
| 位置上下文 | `environment.location.geo_cluster`, `environment.location.poi_nearby` | GNSS+地图服务 | 位置聚类，非原始 GPS |
| 座舱环境 | `environment.cabin.*` | 车内传感器 | 数值型，非原始信号 |
| 车辆状态 | `vehicle_state.*` | CAN 总线/HMI | 应用名、电量、行程时长等 |
| 情感状态 | `affective_state.*` | 情绪识别模块 | 分类结果，非原始图像 |
| 交互历史 | `recent_interactions[]` | 座舱事件总线 | 结构化动作日志+用户反馈 |
| 行程链 | `trip_chain_id` | 行程管理服务 | 行程唯一标识 |
| 对话轮次 | `dialog_turns[]` | ASR/NLU 引擎 | 多轮对话历史（role/text/timestamp/speaker_face_id） |
| 视觉感知 | `visual_perception.*` | 车内外视觉感知模块 | 结构化视觉事件（物品/活动/停车/交通灯），非原始图像 |
| 实体提取 | `extracted_entities[]` | NLU 实体抽取模块 | 人物/地点/爱好等结构化实体 |
| 乘客详情 | `passenger_details[]` | 人脸识别模块 | 乘客 FaceID + 显示名称 |

---

## 第三章 核心数据模型

### 3.1 UCO v3.1（统一上下文对象）

UCO 是系统的唯一输入接口，融合 4.1 的标准化设计 + 7.0 的行程链概念 + 5.0 增强的用户反馈链路。**v3.1 新增对话轮次、视觉感知、实体提取、乘客详情四大多模态扩展字段**，支撑全模态记忆系统。

```json
{
  "schema_version": "3.1",
  "context_id": "ctx_20260216_163000",
  "timestamp": "2026-02-16T16:30:00+08:00",
  "trip_chain_id": "driver_01_W08_Mon",

  "user": {
    "user_id": "driver_01",
    "passengers": ["driver_01", "child_02"]
  },

  "intent": {
    "raw_text": "调低空调温度",
    "parsed_action": "CLIMATE_ADJUST",
    "confidence": 0.95
  },

  "environment": {
    "time_of_day": "afternoon",
    "day_of_week": "weekday",
    "location": {
      "geo_cluster": "home_route",
      "poi_nearby": ["school", "mall"]
    },
    "cabin": {
      "temperature_c": 28,
      "humidity_pct": 65,
      "light_level": "bright"
    }
  },

  "vehicle_state": {
    "speed_kmh": 45,
    "battery_soc_pct": 78,
    "current_app": "climate_control",
    "bluetooth_connected": false,
    "trip_duration_min": 25
  },

  "affective_state": {
    "driver_mood": "neutral",
    "stress_level": 0.3,
    "fatigue_score": 0.1
  },

  "recent_interactions": [
    {
      "action": "set_ac_temp",
      "value": 24,
      "timestamp": "2026-02-16T16:25:00+08:00",
      "user_accepted": true
    }
  ],

  "oem_extensions": {},

  "dialog_turns": [
    {
      "role": "user",
      "text": "老婆说有点热，把空调调到22度",
      "timestamp": "2026-02-16T16:30:00+08:00",
      "speaker_face_id": ""
    },
    {
      "role": "assistant",
      "text": "好的，已将空调温度调至22度",
      "timestamp": "2026-02-16T16:30:01+08:00"
    }
  ],

  "extracted_entities": [
    {
      "entity_type": "PERSON",
      "entity_value": "小丽",
      "entity_context": "老婆说有点热",
      "confidence": 0.85,
      "related_person_face_id": "face_001"
    },
    {
      "entity_type": "HOBBY",
      "entity_value": "钓鱼",
      "entity_context": "我周末喜欢去钓鱼",
      "confidence": 0.9
    }
  ],

  "visual_perception": {
    "cabin_objects": [
      {
        "object_type": "sunglasses",
        "display_name": "墨镜",
        "location_in_cabin": "副驾杯架",
        "detected_at": "2026-02-16T16:30:00+08:00",
        "confidence": 0.92,
        "associated_person_face_id": "face_001"
      }
    ],
    "cabin_activities": [
      {
        "activity_type": "CHILD_PHONE_USE",
        "person_face_id": "face_002",
        "start_time": "2026-02-16T16:15:00+08:00",
        "duration_minutes": 15.0,
        "confidence": 0.88
      }
    ],
    "exterior_events": [
      {
        "event_type": "PARKING",
        "status": "parked",
        "location_geo": {"latitude": 30.2741, "longitude": 120.1551},
        "location_name": "银泰城地下停车场",
        "parking_spot": "B2-037",
        "parking_line_valid": true,
        "confidence": 0.95
      },
      {
        "event_type": "TRAFFIC_LIGHT",
        "status": "red",
        "location_name": "文三路/学院路路口",
        "vehicle_action": "stopped",
        "confidence": 0.97
      }
    ]
  },

  "passenger_details": [
    {
      "passenger_id": "passenger_001",
      "face_id": "face_001",
      "display_name": "小丽"
    }
  ]
}
```

**相比 4.1 UCO v1.0 的增强点：**

- **`trip_chain_id`**：绑定行程链，支撑 EMU 聚类与跨行程场景理解
- **`intent.parsed_action`**：预分类事件类型（12类 P0 场景），降低内核解析负担
- **`recent_interactions[].user_accepted`**：记录用户反馈，驱动技能强度更新
- **`vehicle_state.trip_duration_min`**：行程时长，用于行程固化判断
- **所有字段可选**：缺失即视为未知，支持渐进式接入

**v3.1 新增多模态扩展字段：**

| 字段 | 类型 | 说明 | 来源 |
|------|------|------|------|
| `dialog_turns[]` | 数组 | 多轮对话历史，含 role/text/timestamp/speaker_face_id | ASR/NLU 引擎 |
| `extracted_entities[]` | 数组 | 从对话中提取的结构化实体（人物/地点/爱好/食物等） | NLU 实体抽取 |
| `visual_perception.cabin_objects[]` | 数组 | 车内物品检测（类型/位置/关联人脸） | 车内视觉感知模块 |
| `visual_perception.cabin_activities[]` | 数组 | 车内活动检测（儿童玩手机/乘客吃东西等） | 车内视觉感知模块 |
| `visual_perception.exterior_events[]` | 数组 | 车外事件（停车/红绿灯/交通标线等） | 车外视觉感知模块 |
| `passenger_details[]` | 数组 | 乘客详情（FaceID + 显示名称） | 人脸识别模块 |

**支持的事件类型（`parsed_action`）：**

| 事件类型 | 说明 | 优先级 |
|---------|------|-------|
| `CLIMATE_ADJUST` | 空调/温度调节 | P0 |
| `MEDIA_CONTROL` | 音乐/播客/电台控制 | P0 |
| `NAVIGATION` | 导航/路线相关 | P0 |
| `SEAT_ADJUST` | 座椅调节 | P0 |
| `LIGHTING_ADJUST` | 灯光调节 | P1 |
| `WINDOW_CONTROL` | 车窗控制 | P1 |
| `BLUETOOTH_EVENT` | 蓝牙连接/断开 | P1 |
| `CHILD_CARE` | 儿童看护相关 | P0 |
| `VOICE_COMMAND` | 通用语音指令 | P1 |
| `SYSTEM_ALERT` | 系统告警/异常 | P0 |
| `ITEM_PLACEMENT` | 物品放置记忆 | P2 |
| `TRIP_PLANNING` | 行程规划 | P1 |

### 3.2 EMU（事件记忆单元）

EMU 是记忆系统的原子单位，融合 7.0 的 EMU 结构 + 5.0 增强的溯源能力 + 人类情景记忆的情境绑定特征。

```json
{
  "emu_id": "emu_20260216_163000_climate",
  "timestamp": "2026-02-16T16:30:00+08:00",
  "trip_chain_id": "driver_01_W08_Mon",
  "event_type": "CLIMATE_ADJUST",

  "context_fingerprint": "fp_driver01_afternoon_weekday_homeroute_25-30C_climate",

  "context_snapshot": {
    "location_cluster": "home_route",
    "time_bin": "afternoon",
    "cabin_temp_c": 28,
    "passenger_count": 2,
    "driver_mood": "neutral"
  },

  "action": {
    "type": "set_ac_temp",
    "value": 22,
    "user_initiated": true,
    "user_accepted": true
  },

  "engram_strength": 0.8,
  "state": "EMU_CREATED",
  "source_uco_id": "ctx_20260216_163000",
  "related_emu_ids": [],

  "audit": {
    "created_at": "2026-02-16T16:30:01+08:00",
    "storage_file": "episodic/20260216.enc",
    "hmac_signature": "a1b2c3d4e5f6..."
  }
}
```

**EMU 设计要点：**

| 字段 | 来源 | 设计意图 |
|------|------|---------|
| `context_fingerprint` | 4.1 情境指纹 | 精确匹配检索的一级索引 |
| `context_snapshot` | 5.0 UCO 精简版 | 仅保留影响决策的关键字段，降低存储 |
| `action.user_accepted` | UCO 反馈链路 | 驱动强度更新，区分"系统建议"与"用户确认" |
| `engram_strength` | 7.0 记忆印迹 | 记忆强度 [0.0, 1.0]，驱动遗忘与巩固 |
| `state` | 7.0 状态机 | 生命周期状态管理 |
| `audit.hmac_signature` | 7.0 安全设计 | 防篡改，支持车规审计 |

**强度初始化规则：**

| 事件类型 | 初始强度 | 依据 |
|---------|---------|------|
| 用户主动操作（如手动调空调） | 0.8 | 高意图明确性 |
| 系统主动服务成功（如 AI 调空调被采纳） | 0.75 | 用户正反馈 |
| 对话提及（如"记住这个位置"） | 0.7 | 显式记忆请求 |
| 视觉检测事件（如儿童玩手机） | 0.6 | 需上下文验证 |
| 系统事件（如蓝牙断连） | 0.5 | 被动事件 |

**情绪增强编码（借鉴杏仁核机制）：**

```
if affective_state.driver_mood in ["frustrated", "angry", "anxious"]:
    engram_strength += 0.1  # 情绪增强
if affective_state.stress_level > 0.7:
    engram_strength += 0.05  # 高压力增强
```

### 3.3 SMK（场景记忆）

SMK 是 EMU 聚类后的高阶场景记忆，对应人类记忆中"语义巩固"的产物。

```json
{
  "smk_id": "scene_commute_home_v5",
  "scene_type": "COMMUTE",
  "summary": "工作日傍晚回家：空调22°C + 财经新闻 + 独自驾驶",

  "pattern": {
    "time_bin": ["afternoon", "evening"],
    "day_of_week": ["weekday"],
    "location_cluster": "home_route",
    "cabin_temp_range": [25, 35],
    "passenger_pattern": "solo"
  },

  "action_sequence": [
    {"type": "set_ac_temp", "value": 22, "priority": 1},
    {"type": "play_media", "value": "financial_news", "priority": 2}
  ],

  "emu_ids": ["emu_20260210_...", "emu_20260211_...", "..."],
  "engram_strength": 0.92,
  "success_rate": 0.96,
  "trigger_count": 47,

  "last_updated": "2026-02-16T16:30:01+08:00",
  "user_id_hash": "sha256_driver01"
}
```

**SMK 设计要点：**

- **`pattern`**：结构化场景匹配条件（而非仅依赖聚类），支持规则化快速匹配
- **`action_sequence`**：支持多步动作链（不仅是单一动作），含优先级
- **`success_rate`**：独立于 `engram_strength`，前者衡量"动作正确性"，后者衡量"记忆活跃度"
- **`trigger_count`**：累计触发次数，用于技能提升判断

**场景类型定义：**

| 场景类型 | 说明 | 典型 pattern |
|---------|------|-------------|
| `COMMUTE` | 通勤场景 | weekday + morning/evening + home_route/office_route |
| `FAMILY_OUTING` | 家庭出游 | weekend + multiple_passengers + leisure_route |
| `CHILD_PICKUP` | 接送儿童 | weekday + afternoon + school_route + child_passenger |
| `NIGHT_DRIVE` | 夜间驾驶 | night + solo + any_route |
| `LONG_TRIP` | 长途出行 | trip_duration > 120min + highway |
| `WEATHER_ADAPT` | 天气适应 | rain/snow/fog + any_time |

### 3.4 技能原型（Skill Prototype）

技能原型是 SMK 的"毕业生"——从程序性记忆中蒸馏出的高置信度行动模式。

```json
{
  "skill_id": "skill_commute_climate_v3",
  "source_smk_id": "scene_commute_home_v5",

  "trigger_condition": "weekday AND (afternoon OR evening) AND home_route AND temp>25",
  "action": "set_ac_temp(22)",

  "confidence": 0.96,
  "invocation_count": 47,
  "last_invoked": "2026-02-16",

  "promotion_criteria": {
    "min_success_rate": 0.9,
    "min_trigger_count": 10
  }
}
```

**提升规则：** 只有当 SMK 的 `success_rate >= 0.9` 且 `trigger_count >= 10` 时，才提升为技能原型。技能原型可被中央执行模拟器**直接调用**而无需检索，实现"免检索快速通道"。

### 3.5 用户画像（User Profile）

```json
{
  "user_id_hash": "sha256_driver01",
  "last_updated": "2026-02-16T16:30:01+08:00",

  "preferences": {
    "climate": {
      "preferred_temp_c": 22,
      "confidence": 0.94,
      "context_sensitive": true
    },
    "media": {
      "commute_preference": "financial_news",
      "weekend_preference": "children_songs",
      "night_preference": "light_music"
    }
  },

  "relationships": {
    "child_02": {
      "role": "child",
      "first_seen": "2025-06-01",
      "associated_scenes": ["FAMILY_OUTING", "CHILD_PICKUP"]
    }
  },

  "habits": {
    "commute_home": {
      "typical_time": "17:30-19:00",
      "typical_duration_min": 35,
      "frequency": "daily_weekday"
    }
  }
}
```

**画像更新策略：**

| 画像维度 | 更新来源 | 更新频率 |
|---------|---------|---------|
| 环境偏好 | 空调/座椅/灯光 EMU | 每次高频事件后 |
| 人物关系 | 对话提及 + 乘客检测 | 新关系出现时 |
| 行程习惯 | 行程链 EMU 聚类 | 每周日凌晨 |
| 内容偏好 | 媒体播放 EMU | 每日汇总 |

---

## 第四章 四大核心引擎

### 4.1 记忆印迹生命周期引擎

#### 4.1.1 状态机设计（终极版）

```
                        ┌──────────────────────────────────────────┐
                        │                                          │
  新 UCO 事件 ──→ [EMU_CREATED] ──→ 高频(强度>0.7) ──→ [CONSOLIDATING]
                        │                                          │
                        │ 低频(强度<0.3)                            │ 聚类成功
                        ▼                                          ▼
                   [DECAYING]                               [SMK_FORMED]
                        │                                          │
                        │ 强度<0.1                                  │ 强度>=0.6
                        ▼                                          ▼
                   [FORGOTTEN] ──→ 安全擦除                   [ACTIVE]
                                                            │       │
                                                 被成功回忆  │       │ 30天无触发
                                                 (+0.1)     │       │
                                                            ▼       ▼
                                                     [REINFORCED] → [DECAYING]
                                                            │
                                                     强度>=0.9 且 触发>=10
                                                            ▼
                                                     [SKILL_PROMOTED] ← 新增！
```

**状态定义：**

| 状态 | 说明 | 可执行操作 |
|------|------|----------|
| `EMU_CREATED` | 新事件记忆单元已生成 | 等待强度评估 |
| `CONSOLIDATING` | 高频事件，等待聚类 | 参与 DBSCAN 聚类 |
| `SMK_FORMED` | 聚类成功，场景记忆已形成 | 等待激活 |
| `ACTIVE` | 活跃场景记忆 | 可被 CAR 快速召回，指导主动服务 |
| `REINFORCED` | 被成功回忆，强度提升 | 强度更新后回到 ACTIVE |
| `SKILL_PROMOTED` | 提升为技能原型 | 进入免检索快速通道 |
| `DECAYING` | 衰减中 | 每日强度-0.01 |
| `FORGOTTEN` | 已遗忘 | 安全擦除数据 |

**状态转换规则：**

| 当前状态 | 触发事件 | 新状态 | 强度变化 | 动作 |
|---------|---------|-------|---------|------|
| `EMU_CREATED` | 强度>0.7 且 同 fingerprint 出现>=3次 | `CONSOLIDATING` | 不变 | 加入聚类候选集 |
| `EMU_CREATED` | 强度<0.3 或 7天无触发 | `DECAYING` | -0.01/天 | 标记衰减 |
| `CONSOLIDATING` | DBSCAN 聚类成功 | `SMK_FORMED` | 重置为聚类平均强度 | 生成 SMK 草案 |
| `CONSOLIDATING` | 聚类失败 | `EMU_CREATED` | -0.1 | 保留为孤立 EMU |
| `SMK_FORMED` | 强度>=0.6 | `ACTIVE` | 不变 | 可被检索 |
| `ACTIVE` | 被成功回忆且用户采纳 | `REINFORCED` | +0.1 | 更新 SMK 强度 |
| `ACTIVE` | 高频触发（每周>3次） | `REINFORCED` | +0.05/次 | 更新 SMK 强度 |
| `ACTIVE` | 30天无触发 | `DECAYING` | -0.01/天 | 标记衰减 |
| `REINFORCED` | 强度>=0.9 且 trigger_count>=10 | `SKILL_PROMOTED` | 不变 | 生成技能原型 |
| `REINFORCED` | 其他 | `ACTIVE` | 已更新 | 回到活跃状态 |
| `DECAYING` | 强度<0.1 且 超过保留期 | `FORGOTTEN` | 归零 | 安全擦除 |
| `DECAYING` | 被重新触发 | `ACTIVE` | +0.2 | 复活 |
| `ANY` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 |
| `ANY` | 偏好冲突覆盖 | 当前状态 | 重置为0.5 | 新偏好替代旧偏好 |

#### 4.1.2 强度更新公式

```
S_new = clamp(S_old + Δ_reinforce - Δ_decay, 0.0, 1.0)
```

**强化规则（Δ_reinforce）：**

| 事件 | 增量 | 说明 |
|------|------|------|
| 用户显式确认（"记住这个"） | +0.2 | 最高优先级强化 |
| 被成功回忆且用户采纳 | +0.1 | 正反馈强化 |
| 高频触发（同场景每周>3次） | +0.05/次 | 频率强化 |
| 情绪增强（frustrated/angry） | +0.1（仅初始化时） | 杏仁核机制 |
| 高压力增强（stress>0.7） | +0.05（仅初始化时） | 应激记忆增强 |

**衰减规则（Δ_decay）：**

| 衰减类型 | 公式 | 参数 |
|---------|------|------|
| 时间衰减 | `Δ_time = 0.01 × days_since_last_trigger` | 每日衰减 0.01 |
| 无触发衰减 | `Δ_idle = 0.05 × I(idle_days > 30)` | 30天无触发额外衰减 0.05 |
| 冲突覆盖 | `S_new = 0.5` | 新偏好覆盖旧偏好 |

**衰减调度：**
- 每日凌晨 02:00 执行全局衰减检查
- 仅对 `DECAYING` 状态记忆执行衰减计算
- 后台线程执行，CPU 占用<5%

#### 4.1.3 EMU 生成流程

```
新 UCO 到达
    │
    ▼
┌─ 事件类型识别 ─┐
│ parsed_action  │
└───┬────┬────┬──┘
    │    │    │
    ▼    ▼    ▼
  车控  对话  系统事件
    │    │    │
    └────┼────┘
         │
         ▼
┌─ 初始化强度 ──────────────────────┐
│ base_strength = EVENT_TYPE_MAP[type] │
│ if emotional: strength += 0.1       │
│ if high_stress: strength += 0.05    │
└───────────────┬──────────────────┘
                │
                ▼
┌─ 生成情境指纹 ────────────────────┐
│ fp = hash(user_id : time_bin :    │
│   location_cluster : temp_bin :    │
│   current_app)                     │
└───────────────┬──────────────────┘
                │
                ▼
┌─ 注入行程链 ID ──────────────────┐
│ trip_chain_id = UCO.trip_chain_id │
└───────────────┬──────────────────┘
                │
                ▼
┌─ 关联上下文快照 ─────────────────┐
│ 仅保留影响决策的关键字段           │
└───────────────┬──────────────────┘
                │
                ▼
┌─ 写入 EMU 数据库 ────────────────┐
│ 加密存储 + HMAC 签名              │
└───────────────┬──────────────────┘
                │
                ▼
┌─ 触发强度监控 ───────────────────┐
│ 异步调度 24h 后检查               │
└──────────────────────────────────┘
```

#### 4.1.4 语义巩固流程

```
新 EMU 入库
    │
    ▼
┌─ 触发条件检查 ─────────────────────────────────┐
│ 条件1: 同一行程链新增 EMU >= 5 条（事件驱动）     │
│ 条件2: 用户画像关键维度变化（画像驱动）            │
│ 条件3: 每周日凌晨 02:00（定时驱动）               │
└───────────────┬────────────────────────────────┘
                │ 满足任一条件
                ▼
┌─ 特征提取与归一化 ────────────────────────────────┐
│ features = [                                      │
│   encodeEventType(event_type),      // [0.0, 1.0] │
│   encodeTimeBin(timestamp),         // [0.0, 1.0] │
│   encodeLocation(trip_chain_id),    // [0.0, 1.0] │
│   encodeCabinState(context_snapshot) // [0.0, 1.0] │
│ ]                                                  │
└───────────────┬────────────────────────────────────┘
                │
                ▼
┌─ DBSCAN 聚类 ────────────────────────────────────┐
│ eps = 0.3, min_samples = 3, metric = euclidean    │
└───────────────┬──────────────┬────────────────────┘
                │ 聚类成功      │ 无有效簇
                ▼              ▼
         生成 SMK 草案    保留为孤立 EMU
                │
                ▼
┌─ 计算初始强度 ───────────────────────────────────┐
│ smk.strength = avg(cluster_emus.strength)         │
│ smk.success_rate = count(accepted) / count(total) │
└───────────────┬──────────────────────────────────┘
                │
                ▼
┌─ 生成场景摘要 ───────────────────────────────────┐
│ 基于聚类中心特征生成自然语言摘要                     │
│ 如："工作日傍晚回家：空调22°C + 财经新闻"            │
└───────────────┬──────────────────────────────────┘
                │
                ▼
         写入 SMK 数据库
                │
                ▼
         更新用户画像
```

### 4.2 混合检索引擎（CAR）

#### 4.2.1 三路并行检索架构

```
检索请求（当前 UCO）
         │
         ▼
┌─── 任务类型识别 ────────────────────────────────────┐
│ 参与式会话 / 视觉回忆 / 落域仲裁 / 主动服务           │
└────────────┬────────────────────────────────────────┘
             │
             ▼
┌─── 三路并行检索 ────────────────────────────────────┐
│                                                     │
│  通道1: 指纹精确匹配                                  │
│  • 生成当前 UCO 的 context_fingerprint                │
│  • 哈希查表 → 技能原型库 → SMK 库                     │
│  • 延迟 <1ms                                        │
│                                                     │
│  通道2: 关键词检索（SQLite FTS5）                     │
│  • 索引字段: geo_cluster, event_type, poi_name       │
│  • 适用: "西湖""儿童锁"等精确锚点                      │
│  • 延迟 <5ms                                        │
│                                                     │
│  通道3: 语义向量检索（FAISS IVF-PQ 64维）              │
│  • 适用: "像上次那样凉快"等模糊意图                     │
│  • 索引内存 <8MB                                     │
│  • 延迟 <30ms                                       │
└────────────┬────────────────────────────────────────┘
             │
             ▼
┌─── 动态融合排序 ────────────────────────────────────┐
│                                                     │
│  score = α·vec_score + β·kw_score + γ·fp_score      │
│                                                     │
│  默认权重: α=0.4, β=0.3, γ=0.3                      │
│  动态调整:                                           │
│    • 技能原型命中(强度>0.9) → γ↑至0.6                 │
│    • 模糊意图 → α↑至0.6                              │
│    • 精确锚点 → β↑至0.5                              │
│    • 权重支持 OTA 远程调整                             │
│                                                     │
│  强度加权: final_score = score × engram_strength     │
│  状态过滤: 仅返回 ACTIVE/REINFORCED/SKILL_PROMOTED    │
└────────────┬────────────────────────────────────────┘
             │
             ▼
┌─── 上下文压缩 ──────────────────────────────────────┐
│                                                     │
│  仅注入 Top-3 必要片段（平均 <200 tokens）             │
│  附带溯源标识:                                        │
│  {                                                  │
│    "action": "set_ac_temp(22)",                     │
│    "source": "episodic/20260216.enc#L18",           │
│    "confidence": 0.94,                              │
│    "reason": "过去47次相同情境下的选择"                 │
│  }                                                  │
└─────────────────────────────────────────────────────┘
```

#### 4.2.2 检索策略矩阵

| 任务类型 | 检索策略 | 组合逻辑 | 示例 |
|---------|---------|---------|------|
| **参与式会话** | 最近3条 EMU + 相关 SMK | 意图匹配 + 时间窗口 | "乘客说渴" → 检索"服务区"SMK + 最近"口渴"EMU |
| **视觉回忆** | 精确匹配 visual_anchor | 关键词精确匹配 | "墨镜放哪了" → 检索 visual_anchor="副驾杯架"的 EMU |
| **落域仲裁** | 高频 SMK（强度>0.8） | 指纹匹配优先 | "调低" → 返回"通勤场景"SMK 中的空调偏好 |
| **主动服务** | 当前情境匹配技能原型 | 指纹精确匹配 | 回家路上 → 自动触发"调空调"技能 |
| **跨会话延续** | 最近未完成任务 EMU | 时间窗口 + 状态过滤 | "继续昨天的杭州行程" → 检索未完成导航 EMU |
| **异常恢复** | 系统事件 EMU + 历史处理方案 | 事件类型匹配 | 蓝牙断连 → 检索历史"重连"操作 EMU |

#### 4.2.3 上下文压缩算法

```python
def compress_context(candidates: List[MemoryItem], max_tokens: int = 200) -> str:
    # 1. 按强度降序排列
    sorted_items = sorted(candidates, key=lambda x: x.engram_strength, reverse=True)

    # 2. 提取关键字段（避免完整对话历史）
    compressed = []
    token_count = 0

    for item in sorted_items:
        if token_count >= max_tokens:
            break

        if isinstance(item, SceneMemory):
            snippet = f"[SMK:{item.smk_id}] {item.summary}"
        elif isinstance(item, EventMemoryUnit):
            snippet = f"[EMU:{item.emu_id}] {item.event_type} at {item.timestamp}"
        elif isinstance(item, SkillPrototype):
            snippet = f"[SKILL:{item.skill_id}] {item.trigger_condition} → {item.action}"

        estimated_tokens = len(snippet.split()) * 1.5
        if token_count + estimated_tokens <= max_tokens:
            compressed.append(snippet)
            token_count += estimated_tokens

    # 3. 拼接为紧凑上下文
    return " | ".join(compressed)
```

### 4.3 遗忘管理引擎

融合人类记忆的艾宾浩斯曲线 + 5.0 增强的合规清除 + 7.0 的状态机衰减。

#### 4.3.1 三级遗忘策略

| 记忆类型 | 衰减策略 | 保留策略 | 清除策略 |
|---------|---------|---------|---------|
| **EMU（情景记忆）** | -0.01/天 | 高频→巩固为 SMK | 7天低频自动清除 |
| **SMK（场景记忆）** | -0.005/天 | 高强度永久保留 | 30天无触发清除 |
| **技能原型** | 不衰减 | 永久保留 | 仅用户手动清除 |
| **语义记忆** | 不衰减 | 永久保留 | OTA 更新覆盖 |
| **用户画像** | 不衰减 | 永久保留 | 用户手动清除 |

#### 4.3.2 遗忘调度流程

```
每日凌晨 02:00 触发
         │
         ▼
┌─ 扫描所有 DECAYING 状态记忆 ──────────────────────┐
│ for each memory in DECAYING:                      │
│   memory.strength -= 0.01 × days_since_trigger    │
│   if memory.strength < 0.1 and expired:           │
│     transition_to(FORGOTTEN)                       │
│     secure_erase(memory)                           │
└───────────────────────────────────────────────────┘
         │
         ▼
┌─ 扫描所有 ACTIVE 状态记忆 ────────────────────────┐
│ for each memory in ACTIVE:                        │
│   if days_since_trigger > 30:                     │
│     transition_to(DECAYING)                        │
└───────────────────────────────────────────────────┘
         │
         ▼
┌─ 合规清除检查 ────────────────────────────────────┐
│ 自动删除超过保留期的情景记忆                         │
│ EMU: 7天（低频）/ 30天（中频）                      │
│ SMK: 90天（低频）                                  │
└───────────────────────────────────────────────────┘
```

#### 4.3.3 合规清除 API

```
clear_memories_before(timestamp)        → GDPR "被遗忘权"
clear_memories_by_scene(scene_type)     → 按场景类型清除
clear_memories_by_user(user_id_hash)    → 按用户清除
export_memory_snapshot()                → 用户数据导出（脱敏 JSON）
get_memory_summary()                    → 查看记忆摘要（用于车机设置页）
```

### 4.4 元记忆引擎

从 3.0 继承，简化为座舱场景适用的轻量版。

#### 4.4.1 核心机制

```
输入: 检索结果 + 当前 UCO
输出: 置信度 + 解释 + 冲突标记

核心逻辑:

1. 证据一致性检查:
   若多个 SMK 对同一场景给出不同动作
   → 标记冲突，降低置信度
   → 选择 success_rate 更高的方案

2. 来源可信度加权:
   技能原型 (0.95) > SMK (0.85) > 单条 EMU (0.6)

3. 情境匹配度:
   当前 UCO 与历史成功案例的 fingerprint 相似度
   精确匹配: +0.2
   模糊匹配: +0.1 × cosine_similarity
```

#### 4.4.2 输出格式

**面向用户（默认）：**
```
"已为您调低空调。"
```

**面向用户（追问"为什么？"时）：**
```
"您过去47次在回家路上都设为22°C，现在车内28°C。"
```

**面向开发者（调试模式）：**
```json
{
  "confidence": 0.94,
  "evidence_chain": [
    {"source": "skill_commute_climate_v3", "support": 47, "trust": 0.95},
    {"source": "emu_20260216_163000", "support": 1, "trust": 0.8}
  ],
  "conflicts": [],
  "uncertainty": "无",
  "retrieval_latency_ms": 12,
  "context_tokens_used": 85
}
```

---

## 第五章 感知层与工作层设计

### 5.1 感知缓存（Perceptual Cache）

对应人类感觉记忆，负责 UCO 的短期缓存与预处理。

#### 5.1.1 缓存策略

| 缓存级别 | 内容 | 保留时长 | 用途 |
|---------|------|---------|------|
| L1 | 最近1条完整 UCO | 当前会话 | 工作记忆的直接输入 |
| L2 | 最近3条 UCO 摘要 | 10分钟 | 短期上下文补充 |
| L3 | 最近1小时主题摘要 | 1小时 | 长期趋势感知 |

#### 5.1.2 注意力门控

基于当前任务目标，过滤无关字段：

```python
def attention_gate(uco: UCO, current_task: str) -> UCO:
    """基于当前任务过滤无关 UCO 字段"""
    relevant_fields = TASK_FIELD_MAP[current_task]

    filtered_uco = UCO()
    for field in relevant_fields:
        setattr(filtered_uco, field, getattr(uco, field))

    return filtered_uco

TASK_FIELD_MAP = {
    "CLIMATE_ADJUST": ["cabin.temperature_c", "cabin.humidity_pct",
                       "time_of_day", "location.geo_cluster", "passengers"],
    "MEDIA_CONTROL": ["time_of_day", "passengers", "affective_state",
                      "location.geo_cluster"],
    "NAVIGATION": ["location", "poi_nearby", "trip_duration_min"],
    # ...
}
```

#### 5.1.3 噪声修剪器

抑制传感器瞬时抖动，防止工作记忆污染：

```json
{
  "pruning_rules": [
    {"field": "cabin.temperature_c", "threshold": "±3°C within 300s"},
    {"field": "cabin.light_level", "threshold": ">40% change in 10s"},
    {"field": "affective_state.stress_level", "threshold": ">0.5 change in 60s"}
  ],
  "context_preservation": {
    "keep_last_relevant": 3,
    "ttl_non_critical": "600s"
  }
}
```

### 5.2 工作记忆（Working Memory）

对应人类短时/工作记忆，负责当前任务的上下文管理与决策路由。

#### 5.2.1 多尺度摘要

| 时间尺度 | 内容 | 格式 |
|---------|------|------|
| 最近1轮 | 完整 UCO | 原始 JSON |
| 近5轮 | 关键事件 + 情绪标签 | `[frustrated] 用户调了3次空调` |
| 近1小时 | 主题摘要 + 预测意图 | `通勤回家中，可能需要调空调` |

#### 5.2.2 中央执行模拟器

```python
def central_executive(uco: UCO, working_memory: WorkingMemory) -> Decision:
    """中央执行模拟器：决策路由"""

    # 1. 技能原型快速通道
    skill_match = skill_library.match(uco.context_fingerprint)
    if skill_match and skill_match.confidence > 0.9:
        return Decision(
            action=skill_match.action,
            source="skill_prototype",
            confidence=skill_match.confidence,
            skip_retrieval=True
        )

    # 2. 预测误差检测 → 触发 LTM 检索
    prediction = working_memory.predict_next_action(uco)
    if prediction.error > PREDICTION_ERROR_THRESHOLD:
        retrieval_result = car_engine.retrieve(uco)
        return Decision(
            action=retrieval_result.best_action,
            source="car_retrieval",
            confidence=retrieval_result.confidence
        )

    # 3. 知识类问题 → 认知卸载
    if uco.intent.parsed_action == "VOICE_COMMAND" and is_knowledge_query(uco.intent):
        return Decision(
            action="consult_vehicle_manual",
            source="cognitive_offloading",
            confidence=0.8
        )

    # 4. 默认：基于工作记忆直接响应
    return Decision(
        action=working_memory.default_response(uco),
        source="working_memory",
        confidence=0.6
    )
```

---

## 第六章 动态记忆重组器

### 6.1 算法选型：DBSCAN

| 选型理由 | 说明 |
|---------|------|
| 无需预设簇数量 | 适应动态场景，新场景自动发现 |
| 处理噪声能力强 | 孤立 EMU 自动标记为噪声 |
| 适合低维特征 | 座舱特征维度<=4 |
| 开源实现成熟 | SciPy 兼容，C++ 移植可行 |

### 6.2 特征工程

#### 6.2.1 特征向量构建

```cpp
struct ClusteringFeatures {
    float event_type_encoded;   // 事件类型编码 [0.0, 1.0]
    float time_bin_encoded;     // 时间分桶编码 [0.0, 1.0]
    float location_encoded;     // 位置聚类编码 [0.0, 1.0]
    float cabin_state_encoded;  // 座舱状态编码 [0.0, 1.0]
};

ClusteringFeatures extractFeatures(const EventMemoryUnit& emu) {
    return {
        encodeEventType(emu.event_type),
        encodeTimeBin(parseTime(emu.timestamp)),
        encodeLocation(emu.trip_chain_id),
        encodeCabinState(emu.context_snapshot)
    };
}
```

#### 6.2.2 特征归一化

所有特征通过 Min-Max 归一化至 [0,1] 区间：

| 特征 | 编码方式 |
|------|---------|
| `event_type_encoded` | 预定义映射表（12类事件→[0.0,1.0]） |
| `time_bin_encoded` | 00:00-06:00→0.0, 06:00-12:00→0.33, 12:00-18:00→0.66, 18:00-24:00→1.0 |
| `location_encoded` | 基于行程链聚类中心距离归一化 |
| `cabin_state_encoded` | 温度/光照等线性归一化（15~35°C→0.0~1.0） |

### 6.3 聚类参数

| 参数 | 取值 | 调优依据 |
|------|------|---------|
| `eps` | 0.3 | 特征空间归一化后，0.3 可覆盖"相似场景" |
| `min_samples` | 3 | 确保簇有统计意义 |
| `metric` | euclidean | 特征向量为数值型 |

### 6.4 重组触发条件

| 触发类型 | 条件 | 优先级 | 执行时机 |
|---------|------|-------|---------|
| 事件驱动 | 同一行程链新增 EMU >= 5 条 | 高 | EMU 入库后立即检查 |
| 画像驱动 | 用户画像关键维度变化 | 中 | 画像更新后异步触发 |
| 定时驱动 | 每周日凌晨 02:00 | 低 | 系统空闲时段 |

### 6.5 性能优化

| 优化点 | 方案 | 效果 |
|-------|------|------|
| 特征维度压缩 | 4维→2维（PCA） | 聚类速度↑30%，精度损失<2% |
| 增量聚类 | 仅对新 EMU 聚类，复用历史簇 | 耗时从 O(n²)→O(n) |
| 后台执行 | 低优先级线程，CPU 占用<5% | 不影响实时服务 |
| 索引加速 | KD-Tree 预构建特征空间 | DBSCAN 邻居查询提速 50% |
| 熔断机制 | 聚类超时>1s 自动中止 | 记录 DTC，不阻塞主流程 |

### 6.6 实验验证基线

| 参数组合 | 准确率 | 召回率 | F1-score |
|---------|-------|-------|---------|
| eps=0.2, min_samples=3 | 82.1% | 78.5% | 80.2% |
| **eps=0.3, min_samples=3** | **86.7%** | **84.2%** | **85.4%** |
| eps=0.4, min_samples=3 | 83.5% | 86.1% | 84.8% |
| eps=0.3, min_samples=5 | 80.2% | 75.6% | 77.8% |

---

## 第七章 安全总线设计

### 7.1 存储架构

```
/neuromem_secure/
├── episodic/                    # 情景记忆（AES-256-GCM 加密）
│   ├── 20260216.enc             # 当日 EMU 集合
│   └── 20260215.enc
├── scenes/                      # 场景记忆
│   ├── commute_home_v5.enc
│   └── family_outing_v2.enc
├── skills/                      # 技能原型（永久保留）
│   └── climate_home.enc
├── semantic/                    # 语义记忆（车辆知识库）
│   └── manual_facts.enc
├── profile/                     # 用户画像
│   └── driver_01.enc
├── indexes/                     # 派生索引 + 元数据
│   ├── fingerprint.idx          # 指纹哈希索引
│   ├── fts5.idx                 # 关键词倒排索引
│   ├── faiss.idx                # 向量索引
│   └── index.meta               # 索引元数据
└── audit/                       # 审计日志
    └── lifecycle.log            # 状态转换日志（DTC 兼容）
```

### 7.2 行程固化机制

```
触发条件:
  熄火信号 AND 行程时长 > 15min AND 速度 < 3km/h 持续 60s

执行逻辑:
  1. 扫描本次行程工作记忆中的高价值 EMU（强度 > 0.7）
  2. 静默写入 LTM（耗时 < 200ms，不阻塞下电流程）
  3. 固化失败仅记录 DTC，不中断车辆下电
  4. 固化内容自动纳入用户可清除范围
  5. 仅存储脱敏后的技能原型，无原始语音/图像
```

```cpp
void onTripEnding(const UCO& uco, TripContext& ctx) {
    if (ctx.isCriticalPreferenceDetected()) {
        ProceduralMemory newSkill = {
            .pattern = generateFingerprint(uco),
            .action = ctx.getMostFrequentAction(),
            .confidence = ctx.getSuccessRate(),
            .source = "trip_end_flush",
            .timestamp = getCurrentTime()
        };
        ltm.saveProceduralMemory(newSkill, {.silent = true});
        ctx.markFlushed();
    }
}
```

### 7.3 数据安全设计

| 风险维度 | 增强措施 | 认证标准 |
|---------|---------|---------|
| **功能安全** | 所有引擎失败时降级为无记忆模式 | ISO 26262 ASIL-B |
| **数据完整性** | EMU/SMK 存储附加 HMAC 签名 | ISO 21434 |
| **存储加密** | AES-256-GCM + HSM 密钥管理 | ISO 21434 |
| **传输安全** | 端云同步使用 TLS 1.3 | UN R155 |
| **隐私保护** | 用户清除 API + 自动过期 | GDPR/CCPA/个保法 |
| **实时性能** | 检索超时熔断（100ms） | 车规实时性要求 |
| **资源占用** | RAM<95MB, ROM 增量<5MB | 车规资源预算 |
| **OTA 维护** | 索引重建支持后台静默执行 | CPU 占用<15% |

### 7.4 索引自愈机制

```
系统启动时:
  1. 校验 index.meta 中的模型指纹与当前版本
  2. 若不匹配 → 后台重建索引
  3. 重建过程中使用降级检索（仅指纹匹配）
  4. 重建完成后自动切换至完整检索模式
  5. 重建进度可通过诊断接口查询
```

### 7.5 隐私合规矩阵

| 法规 | 要求 | NeuroMem 实现 |
|------|------|-------------|
| **GDPR Art.17** | 被遗忘权 | `clear_memories_before(timestamp)` |
| **GDPR Art.20** | 数据可携带权 | `export_memory_snapshot()` 输出脱敏 JSON |
| **CCPA** | 用户数据导出 | 同上 |
| **中国个保法** | 最小必要原则 | 仅存储结构化上下文，无原始数据 |
| **等保2.0三级** | 加密存储 | AES-256-GCM + HSM |

---

## 第八章 座舱核心用例场景

### 8.1 场景1：个性化环境调节

**用户行为：**
- 周一至周五 18:00–19:00，从公司回家路上，说"调低空调"
- 车内温度通常 26°C+，湿度高

**传统系统：** 每次都要语音指令

**NeuroMem-AI Ultimate：**

```
1. 感知层接收 UCO：
   {time: "evening", day: "weekday", location: "home_route", temp: 28°C}

2. 中央执行模拟器检查技能原型库：
   skill_commute_climate_v3 命中！
   trigger: "weekday AND evening AND home_route AND temp>25"
   action: "set_ac_temp(22)"
   confidence: 0.96

3. 直接执行（免检索快速通道）：
   → 自动将空调设为 22°C

4. 元记忆输出：
   用户端："已为您调低空调。"
   追问时："您过去47次在回家路上都设为22°C。"
```

### 8.2 场景2：上下文感知娱乐推荐

**用户行为：**
- 周末早晨带孩子出行，播放儿歌
- 晚上独自驾驶时听播客

**NeuroMem-AI Ultimate：**

```
1. UCO 识别：
   {day: "weekend", time: "morning", passengers: ["driver", "child"]}

2. SMK 匹配：
   scene_family_outing_v2 命中
   action_sequence: [play_media("children_songs")]

3. 自动推荐：
   → "检测到有小朋友同行，为您播放儿歌频道。"
```

### 8.3 场景3：异常恢复与解释

**系统事件：**
- 蓝牙突然断连，音乐中断
- 用户皱眉（情绪检测）

**NeuroMem-AI Ultimate：**

```
1. UCO 事件：
   {event: "BLUETOOTH_EVENT", bluetooth_connected: false,
    driver_mood: "frustrated"}

2. CAR 检索历史处理方案：
   EMU 记录：过去5次蓝牙断连，用户4次选择"重连"

3. 元记忆评估：
   confidence: 0.8（4/5 = 80%）

4. 主动服务：
   → 直接执行重连（置信度>0.7）
   → "蓝牙已重连，继续播放。"
```

### 8.4 场景4：跨会话任务延续

**用户行为：**
- 昨天说"查一下周末去杭州的路线"，但未出发
- 今天启动车辆

**NeuroMem-AI Ultimate：**

```
1. 行程固化：昨天熄火前，"杭州导航"EMU 被固化到 LTM

2. 今天启动时，CAR 检索未完成任务：
   EMU: {event: "NAVIGATION", destination: "杭州", status: "planned"}

3. 主动提醒：
   → "继续昨天的杭州行程吗？预计2小时。"
```

---

## 第九章 系统接口定义

### 9.1 gRPC 服务接口

```protobuf
service NeuroMemService {
    // 核心记忆操作
    rpc ProcessContext(UCO) returns (MemoryResponse);
    rpc RetrieveMemory(RetrievalRequest) returns (RetrievalResponse);
    rpc ProvideFeedback(FeedbackRequest) returns (FeedbackResponse);

    // 记忆管理
    rpc GetMemorySummary(SummaryRequest) returns (SummaryResponse);
    rpc ClearMemories(ClearRequest) returns (ClearResponse);
    rpc ExportSnapshot(ExportRequest) returns (ExportResponse);

    // 系统管理
    rpc GetSystemStatus(StatusRequest) returns (StatusResponse);
    rpc GetDiagnostics(DiagRequest) returns (DiagResponse);
}
```

### 9.2 输出格式

```json
{
  "response_id": "resp_20260216_163001",
  "suggested_actions": [
    {
      "action_type": "set_ac_temp",
      "value": 22,
      "priority": 1,
      "confidence": 0.94,
      "source": "skill_commute_climate_v3"
    }
  ],
  "explanation": {
    "user_facing": "已为您调低空调。",
    "user_facing_detailed": "您过去47次在回家路上都设为22°C，现在车内28°C。",
    "developer": {
      "retrieval_method": "skill_prototype_direct",
      "retrieval_latency_ms": 0.8,
      "context_tokens_used": 0,
      "evidence_chain": [
        {"source": "skill_commute_climate_v3", "support": 47, "trust": 0.95}
      ]
    }
  },
  "metadata": {
    "processing_time_ms": 5,
    "memory_state": {
      "active_smk_count": 12,
      "active_skill_count": 5,
      "total_emu_count": 234
    }
  }
}
```

---

## 第十章 资源预算与性能指标

### 10.1 资源预算

| 指标 | 预算 | 说明 |
|------|------|------|
| **RAM** | <95MB | 记忆库<80MB + 索引<15MB |
| **ROM 增量** | <8MB | 内核<3MB + 索引<5MB |
| **检索延迟** | <50ms (P99) | 三路并行，熔断 100ms |
| **聚类耗时** | <500ms (1000 EMU) | 后台线程，CPU<5% |
| **年存储增量** | <150MB | 经压缩+遗忘清理 |
| **固化耗时** | <200ms | 不阻塞下电流程 |
| **内核二进制** | <3MB | C++17 实现 |

### 10.2 性能指标

| 类别 | 指标 | 目标值 |
|------|------|-------|
| **效率** | 平均 Token/任务 | <200 |
| **效率** | 平均检索延迟 | <30ms (P50), <50ms (P99) |
| **智能** | 技能复用率 | >60%（高频场景） |
| **智能** | 场景召回准确率 | >=90% |
| **智能** | 聚类准确率 | >=85% |
| **安全** | DTC 覆盖率 | 100% |
| **安全** | 固化成功率 | >=99.5% |
| **体验** | 用户采纳率 | >=80% |
| **体验** | "偏好丢失"投诉率 | <1% |
| **进化** | 技能原型生成速度 | <7天（从首次行为到技能提升） |
| **进化** | 遗忘合理性得分 | >=0.9 |

### 10.3 评估指标（扩展）

| 类别 | 指标 | 说明 |
|------|------|------|
| **元认知** | 置信度校准误差（ECE） | 预测置信度与实际准确率的偏差 |
| **元认知** | 冲突检测准确率 | 正确识别矛盾记忆的比例 |
| **具身性** | 情境指纹命中率 | 指纹精确匹配的成功比例 |
| **具身性** | 情绪增强有效率 | 情绪增强记忆被成功回忆的比例 |
| **演化性** | SMK 生成速度 | 从首条 EMU 到 SMK 形成的平均时间 |
| **演化性** | 技能提升率 | SMK 成功提升为技能原型的比例 |
| **鲁棒性** | 高不确定性任务失败率 | 低置信度场景下的错误率 |
| **鲁棒性** | 索引自愈成功率 | 索引损坏后自动恢复的成功比例 |

---

## 第十一章 与各版本的关键差异总结

| 维度 | 之前各版本的问题 | Ultimate 方案的解法 |
|------|----------------|-------------------|
| **理论 vs 工程** | 2.0/3.0 理论过重，4.1 工程过简 | **三层四引擎**：人类记忆三层模型 × 四个工程化引擎，1:1 映射 |
| **记忆演化** | 4.1/5.0 静态存储 | **记忆印迹状态机** + **SKILL_PROMOTED** 新状态：EMU→SMK→技能原型的完整晋升通路 |
| **检索精度** | 单一检索方式 | **三路融合 + 动态权重 + 强度加权**：指纹/关键词/向量并行，按场景自适应 |
| **可解释性** | 黑盒或过度技术化 | **双层解释**：用户看到"回忆式"自然语言，开发者看到完整证据链 |
| **遗忘智能** | 被动衰减或无遗忘 | **三级遗忘策略**：EMU(7天)/SMK(30天)/技能(永久)，对齐人类记忆衰减规律 |
| **情绪增强** | 仅作标签 | **情绪增强编码**：frustrated 时初始强度+0.1，借鉴杏仁核机制 |
| **行程连续性** | 熄火即丢失 | **行程固化器**：下电前 200ms 内静默写入，关键偏好零丢失 |
| **架构复杂度** | 3.0 过度复杂 | **剔除 CLIP/多Agent/架构演化**，聚焦座舱核心场景 |
| **车规就绪** | 多数版本缺乏车规考量 | **全链路 ASIL-B + HMAC + HSM + DTC**，从设计阶段内建安全 |

---

## 第十二章 落地路线图

### 12.1 分阶段实施计划

| 阶段 | 周期 | 交付物 | 验证目标 |
|------|------|--------|---------|
| **Phase 1: 核心内核** | 8周 | UCO v3.0 Schema + EMU/SMK 数据模型 + 指纹检索 + SQLite 存储 | 单场景（空调）端到端跑通 |
| **Phase 2: 记忆印迹引擎** | 6周 | 状态机 + DBSCAN 重组 + 强度管理 + 遗忘管理 | 聚类准确率>=85%，强度收敛合理 |
| **Phase 3: 混合检索 + 元记忆** | 6周 | 三路融合检索 + 置信度评估 + 溯源 API | 关键场景召回率>=90%，延迟<50ms |
| **Phase 4: 安全加固** | 4周 | 行程固化 + HMAC + 加密存储 + 合规 API | 通过安全审计 |
| **Phase 5: 车规认证** | 8周 | ASIL-B 测试报告 + 隐私合规报告 | ISO 26262 / GDPR 认证 |

**总周期：约32周（8个月）**

### 12.2 技术栈选型

| 组件 | 技术选型 | 说明 |
|------|---------|------|
| **内核语言** | C++17 / Rust | 车规级性能与安全 |
| **存储引擎** | SQLite 3.x | 轻量、嵌入式、车规验证 |
| **向量索引** | FAISS (IVF-PQ) | 64维量化，内存<8MB |
| **关键词索引** | SQLite FTS5 | 内置全文检索 |
| **加密** | AES-256-GCM + HSM | 车规级加密 |
| **通信协议** | gRPC / AIDL / SOME/IP | 多平台适配 |
| **序列化** | Protobuf 3 | 高效二进制序列化 |
| **操作系统** | Automotive Linux / Android Automotive | 主流座舱 OS |
| **芯片平台** | Qualcomm SA8650 / NVIDIA Orin / Huawei MDC | 主流座舱芯片 |

### 12.3 交付物清单

| 组件 | 说明 |
|------|------|
| `neuromem_core_ultimate.so` | 记忆内核（C++17，<3MB） |
| `UCO Schema v3.0` | JSON Schema + Protobuf 定义 |
| `OEM Adapter SDK` | SA8650/Orin/MDC 的 UCO 转换模板 |
| `Privacy Compliance API` | GDPR/CCPA/个保法合规接口 |
| `Simulator CLI` | UCO 注入测试工具 |
| `memory_pruning.json` | 噪声修剪配置模板 |
| `index.meta Schema` | 索引元数据格式定义 |
| `lifecycle.log Format` | 审计日志格式定义 |

---

## 第十三章 端云协同设计（可选增强）

### 13.1 端侧核心职责

- 记忆印迹三阶段全流程执行（EMU→SMK→CAR）
- 记忆强度实时更新
- 低延迟检索（<50ms）
- 行程固化
- 加密存储

### 13.2 云侧增强（可选）

| 云侧任务 | 输入 | 输出 | 隐私保障 |
|---------|------|------|---------|
| 跨周模式挖掘 | 脱敏行程链摘要 | "用户每月第一周日固定去商场" | 时间模糊±6小时 |
| 个性化场景生成 | SMK 聚合摘要 | "雨天自动开雾灯"规则 | 位置聚类至城市级 |
| 模型迭代 | 匿名化检索日志 | 优化 CAR 算法权重 | 移除所有 PII |

### 13.3 同步机制

```
端侧记忆引擎 → 用户授权 → 生成脱敏摘要包（加密）
    → 上传至云挖掘平台（TLS 1.3）
    → 云侧挖掘周级模式
    → 下发新场景规则（如"雨天模式"）
    → 端侧更新 SMK 库（强度初始化 0.6）
```

---

## 第十四章 全模态记忆系统（v3.1 扩展）

> **v2.0 新增章节**（2026-02-17）：本章描述 NeuroMem-AI Ultimate 从单一事件记忆向全模态记忆系统的演进，新增对话记忆、视觉记忆、个人信息记忆三大存储模块，以及视觉记忆 Recall 和基础记忆交互两大应用场景。

### 14.1 需求概述

通过端侧多模态数据感知（语音、视觉、触屏操作），在保护隐私的前提下实时感知、理解并记忆乘员身份、偏好与上下文，为个性化服务（如车控、导航、娱乐等）和记忆问答等场景提供低延迟的端侧记忆支持。

#### 14.1.1 全模态记忆系统

| 记忆类型 | 说明 | 典型场景 |
|---------|------|---------|
| **长短期对话记忆** | 临时保存对话历史（短期）+ 持久存储对话纪要（长期），实现跨行程连贯对话 | "我刚才说的那个餐厅叫什么？""上周我们聊到的那个话题" |
| **个人信息记忆** | 提取和存储用户的基本身份与社会属性（姓名、年龄、职业、爱好等） | "我叫张三，在阿里巴巴工作""我喜欢钓鱼" |
| **人物关系记忆** | 通过对话分析提取人物关系（丈夫、妻子、父亲、母亲、同事等），并通过视觉 FaceID 关联到具体人物 | "老婆说有点热"→ 识别"老婆"= FaceID face_001 = "小丽" |
| **个人偏好记忆** | 记录用户在座舱环境中的个性化偏好（音乐、视频、饮食、车控等） | "我喜欢听周杰伦""空调温度调到22度最舒服" |
| **人车关键事件记忆** | 捕捉和记录用户与车辆交互的关键行为或情境（睡觉、情绪、充电/加油/事故等） | "昨天在高速上差点追尾""上次在银泰充电" |

#### 14.1.2 视觉记忆 Recall

结合多模态信息分析车内车外的关键事件，支持用户通过语音回溯查询。

**车内视觉记忆 Recall：**

| 能力 | 说明 | 用户问法示例 |
|------|------|------------|
| **易遗落物品追踪** | 记录物品在车内的放置位置和关联人物 | "我的墨镜放哪了？""钥匙在车上吗？" |
| **儿童状态监控** | 记录儿童在车内的活动状态和持续时长 | "宝宝玩了多久手机了？""孩子睡着了吗？" |
| **乘客特殊行为记忆** | 记录乘客在车内的特殊行为 | "昨天是谁在车上吃薯片？""上次谁在后排睡觉了？" |

**车外视觉记忆 Recall：**

| 能力 | 说明 | 用户问法示例 |
|------|------|------------|
| **红绿灯记忆回溯** | 记录经过路口时的红绿灯状态和车辆行为 | "刚那个路口我闯红灯了吗？""上个路口是红灯还是绿灯？" |
| **车位记忆回溯** | 记录停车位置、车位编号和停车场信息 | "我上次停的车位挺方便的，在什么位置？""车停在几楼？" |
| **停车标线识别** | 记录停车位置的标线合规性 | "我刚停车的那个地方可以停车的吧？""那个车位是不是禁停区？" |

#### 14.1.3 基础记忆交互

结合记忆系统记忆的信息回复用户的问题，支持三大交互模式：

| 交互模式 | 说明 | 用户问法示例 |
|---------|------|------------|
| **记忆导航** | 结合记忆中的地点信息发起导航 | "导航去我上周去过的那家餐厅""导航去你昨天给我推荐的那个餐厅" |
| **记忆点播** | 结合记忆中的媒体信息点播多媒体 | "播放前两天我听了好几遍的那首歌""播放刚才我老婆说的那首歌" |
| **记忆问答** | 结合记忆中的关键事件回答用户问题 | "我上周跟我女儿去的那个儿童乐园叫什么来着？""宝宝昨天说想看的那个电影是什么？""老婆昨天说她最近喜欢的那个歌手是谁来着？""我儿子最近在学校里表现怎么样？" |

### 14.2 架构扩展：v3.1 新增模块

#### 14.2.1 新增存储模块

在长时记忆层（LTM）中新增三大存储模块，与原有的 EMU/SMK/Skill 存储并行：

```
┌─────────────────────────────────────────────────────────────────────┐
│                    长时记忆层（LTM）v3.1 扩展                         │
│                                                                     │
│  ┌─────────────── 原有存储 ──────────────┐                          │
│  │ EMU Store │ SMK Store │ Skill Store   │                          │
│  └───────────────────────────────────────┘                          │
│                                                                     │
│  ┌─────────────── v3.1 新增存储 ─────────┐                          │
│  │                                       │                          │
│  │  ┌─────────────────────────────────┐  │                          │
│  │  │ ConversationMemoryStore         │  │                          │
│  │  │ • 短期对话历史（最近 N 轮）       │  │                          │
│  │  │ • 长期对话纪要（摘要+实体）       │  │                          │
│  │  │ • FTS5 全文索引                  │  │                          │
│  │  │ • 按 session/trip 组织           │  │                          │
│  │  └─────────────────────────────────┘  │                          │
│  │                                       │                          │
│  │  ┌─────────────────────────────────┐  │                          │
│  │  │ VisualMemoryStore               │  │                          │
│  │  │ • 车内物品记忆（类型/位置/人脸）  │  │                          │
│  │  │ • 车内活动记忆（类型/人脸/时长）  │  │                          │
│  │  │ • 停车记忆（位置/车位/标线）      │  │                          │
│  │  │ • 交通事件记忆（红绿灯/状态）     │  │                          │
│  │  └─────────────────────────────────┘  │                          │
│  │                                       │                          │
│  │  ┌─────────────────────────────────┐  │                          │
│  │  │ UserProfileStore (扩展)          │  │                          │
│  │  │ • PersonalInfo（姓名/年龄/职业） │  │                          │
│  │  │ • FaceID ↔ 人物关系绑定          │  │                          │
│  │  │ • 关系图谱增强（对话提取+视觉）   │  │                          │
│  │  └─────────────────────────────────┘  │                          │
│  └───────────────────────────────────────┘                          │
└─────────────────────────────────────────────────────────────────────┘
```

#### 14.2.2 ProcessContext 扩展流程

在原有的 Step 1-7 基础上，新增 Step 7a/7b/7c 处理多模态数据：

```
ProcessContext(UCO v3.1)
    │
    ├── Step 1-7: 原有流程（UCO 验证 → EMU 生成 → 强度管理 → ...）
    │
    ├── Step 7a: 对话记忆处理
    │   ├── 提取 UCO.dialog_turns → 存入 ConversationMemoryStore
    │   ├── 提取 UCO.extracted_entities → 更新 PersonalInfo
    │   └── 建立 FTS5 索引（支持对话内容全文检索）
    │
    ├── Step 7b: 视觉记忆处理
    │   ├── 提取 UCO.visual_perception.cabin_objects → 存入物品记忆
    │   ├── 提取 UCO.visual_perception.cabin_activities → 存入活动记忆
    │   └── 提取 UCO.visual_perception.exterior_events → 存入停车/交通记忆
    │
    └── Step 7c: 个人信息与关系处理
        ├── 提取 UCO.extracted_entities[type=PERSON] → 更新关系图谱
        ├── 提取 UCO.passenger_details → FaceID 绑定
        └── 提取 UCO.extracted_entities[type=HOBBY/FOOD/...] → 更新个人偏好
```

#### 14.2.3 RetrieveMemory 多模态扩展

CAR 引擎的 `searchMultiModal` 新增通道，支持跨对话/视觉/个人信息的联合检索：

| TaskType | 检索范围 | 典型查询 |
|---------|---------|---------|
| `PARTICIPATORY_DIALOGUE` | 对话记忆 + EMU + SMK | "我刚才说的那个餐厅" |
| `VISUAL_RECALL` | 视觉记忆（物品/活动/停车/交通） | "墨镜放哪了""刚才闯红灯了吗" |
| `CROSS_SESSION` | 对话记忆 + EMU（跨行程） | "上周聊到的那个话题" |
| `MEMORY_NAVIGATION` | 对话记忆 + EMU（地点相关） | "导航去上周去过的餐厅" |
| `MEMORY_MEDIA` | 对话记忆 + EMU（媒体相关） | "播放老婆说的那首歌" |
| `MEMORY_QA` | 全模态联合检索 | "儿子最近在学校表现怎么样" |

### 14.3 代码实现清单

| 模块 | 文件 | 变更内容 |
|------|------|---------|
| **数据模型** | `src/common/types.h` | 新增 `DialogTurn`, `ExtractedEntity`, `VisualPerception`, `CabinObjectInfo`, `CabinActivityInfo`, `ExteriorEventInfo`, `PersonalInfo`, `PassengerDetail` 等结构体 |
| **UCO 验证** | `src/core/perceptual_cache/uco_validator.h` | UCO v3.0 → v3.1，新增多模态字段验证 |
| **配置** | `src/common/config.h` | 新增 `ConversationMemoryConfig`, `VisualMemoryConfig` 配置段 |
| **对话记忆存储** | `src/core/long_term_memory/conversation_memory_store.h/.cpp` | 新增 `ConversationMemoryStore` 类，支持对话轮次 CRUD + FTS5 全文检索 |
| **视觉记忆存储** | `src/core/long_term_memory/visual_memory_store.h/.cpp` | 新增 `VisualMemoryStore` 类，支持物品/活动/停车/交通事件的存储与查询 |
| **用户画像存储** | `src/core/long_term_memory/user_profile_store.h/.cpp` | 扩展 `UserProfileStore`，新增 `PersonalInfo` 存储和 FaceID 绑定 |
| **用户画像引擎** | `src/engine/user_profile/user_profile_engine.h/.cpp` | 扩展 `UserProfileEngine`，新增 `updatePersonalInfo()`, `bindFaceIdToRelationship()`, `resolveNameByFaceId()` |
| **服务层** | `src/service/neuromem_service.h/.cpp` | `processContext` 新增 Step 7a/7b/7c；`retrieveMemory` 新增多模态检索；`getMemorySummary` 新增 v3.1 字段 |
| **多模态检索** | `src/engine/car_retrieval/keyword_searcher.h/.cpp` | 新增 `searchMultiModal()` 方法，支持跨 store 联合检索 |

### 14.4 存储架构扩展

在原有的 `/neuromem_secure/` 目录结构基础上新增：

```
/neuromem_secure/
├── ... (原有目录)
├── conversations/               # 对话记忆（v3.1 新增）
│   ├── dialog_history.enc       # 对话轮次历史
│   └── dialog_summaries.enc     # 对话纪要
├── visual/                      # 视觉记忆（v3.1 新增）
│   ├── cabin_objects.enc        # 车内物品记忆
│   ├── cabin_activities.enc     # 车内活动记忆
│   ├── parking_events.enc       # 停车记忆
│   └── traffic_events.enc       # 交通事件记忆
└── indexes/
    ├── ... (原有索引)
    ├── conversation_fts.idx     # 对话全文索引（v3.1 新增）
    └── visual_fts.idx           # 视觉记忆索引（v3.1 新增）
```

### 14.5 设计约束

| 约束项 | 要求 | 说明 |
|-------|------|------|
| 对话记忆存储延迟 | <5ms | 不阻塞 processContext 主流程 |
| 视觉记忆存储延迟 | <3ms | 结构化数据直接写入 |
| 多模态检索延迟 | <50ms (P99) | 与原有 CAR 检索延迟一致 |
| 对话历史保留 | 短期：当前 session；长期：90 天 | 超期自动清理 |
| 视觉记忆保留 | 物品：7 天；停车：30 天；交通：24 小时 | 按类型差异化保留 |
| PersonalInfo 保留 | 永久（用户可手动清除） | 与用户画像同生命周期 |
| 隐私合规 | 视觉数据仅存储结构化描述，不存储原始图像 | 零原始数据原则 |
| FaceID 存储 | 仅存储 FaceID 哈希，不存储人脸特征向量 | 隐私最小化 |

### 14.6 全模态记忆交互场景

#### 场景5：记忆问答 — 人物关系 + 对话回溯

```
用户："老婆昨天说她最近喜欢的那个歌手是谁来着？"

1. NLU 解析意图：记忆问答，关键词="老婆""歌手""喜欢"
2. 关系解析："老婆" → FaceID face_001 → "小丽"
3. CAR 多模态检索：
   ├── 对话记忆：搜索 speaker_face_id=face_001 的对话，关键词="歌手""喜欢"
   ├── 命中：[昨天 16:30] 小丽说："最近好喜欢周杰伦的新专辑"
   └── confidence: 0.92
4. 回答："小丽昨天说她最近喜欢周杰伦，特别是他的新专辑。"
```

#### 场景6：视觉记忆 Recall — 物品追踪

```
用户："我的墨镜放哪了？"

1. NLU 解析意图：视觉回忆，物品="墨镜"
2. CAR 视觉记忆检索：
   ├── VisualMemoryStore.queryObjectsByType("sunglasses")
   ├── 命中：[今天 14:05] 墨镜 → 副驾杯架，关联人脸 face_001（小丽）
   └── confidence: 0.92
3. 回答："您的墨镜在副驾杯架上，是小丽放的。"
```

#### 场景7：记忆导航 — 对话 + 地点关联

```
用户："导航去我上周去过的那家餐厅"

1. NLU 解析意图：记忆导航，时间="上周"，地点类型="餐厅"
2. CAR 多模态检索：
   ├── 对话记忆：搜索包含"餐厅"的对话
   ├── EMU 检索：搜索 event_type=NAVIGATION，时间范围=上周
   ├── 命中：[上周六 12:15] 导航至"楼外楼"，geo=(30.25, 120.15)
   └── confidence: 0.88
3. 回答："找到了，上周六去的楼外楼，要导航过去吗？"
```

#### 场景8：记忆点播 — 对话 + 人物关联

```
用户："播放刚才我老婆说的那首歌"

1. NLU 解析意图：记忆点播，人物="老婆"，媒体类型="歌"
2. 关系解析："老婆" → FaceID face_001 → "小丽"
3. CAR 多模态检索：
   ├── 对话记忆：搜索 speaker_face_id=face_001，关键词="歌""播放""听"
   ├── 命中：[10分钟前] 小丽说："这首《晴天》好好听啊"
   └── confidence: 0.90
4. 回答："好的，为您播放周杰伦的《晴天》。"
```

---

## 第十四章 异常处理设计

### 14.1 异常场景与处理策略

| 异常场景 | 检测方式 | 处理策略 | 恢复机制 |
|---------|---------|---------|---------|
| 聚类失败 | DBSCAN 返回空簇 | 保留为孤立 EMU，强度-0.1 | 7天后重新尝试聚类 |
| 强度溢出 | 强度>1.0 或<0.0 | 截断至 [0.0,1.0]，记录 DTC | 重置为 0.5 并告警 |
| 状态机死锁 | 状态停留>7天 | 强制迁移至 DECAYING | 人工介入审计 |
| 数据库写入失败 | SQLite 错误码 | 重试3次（间隔1s） | 仍失败则进入安全模式（仅内存缓存） |
| 索引损坏 | 启动时校验失败 | 后台重建索引 | 重建期间使用降级检索 |
| 检索超时 | 延迟>100ms | 熔断，返回空结果 | 记录 DTC，下次降低检索范围 |
| 固化失败 | 写入超时>200ms | 仅记录 DTC | 不中断车辆下电流程 |
| HMAC 校验失败 | 签名不匹配 | 标记记忆为不可信 | 隔离并告警 |

### 14.2 降级策略

```
Level 0 (正常):     全功能运行
Level 1 (索引降级):  仅指纹匹配，关闭向量/关键词检索
Level 2 (检索降级):  仅技能原型直接匹配，关闭 CAR
Level 3 (安全模式):  关闭记忆系统，所有请求返回空结果
```

---

## 附录

### 附录A：术语表

| 术语 | 全称 | 说明 |
|------|------|------|
| UCO | Unified Context Object | 统一上下文对象，系统唯一输入格式 |
| EMU | Event Memory Unit | 事件记忆单元，记忆的原子单位 |
| SMK | Scene Memory Knowledge | 场景记忆库，EMU 聚类后的高阶记忆 |
| CAR | Context-Aware Retrieval | 情境感知检索，混合检索引擎 |
| LTM | Long-Term Memory | 长时记忆 |
| DBSCAN | Density-Based Spatial Clustering of Applications with Noise | 密度聚类算法 |
| HMAC | Hash-based Message Authentication Code | 基于哈希的消息认证码 |
| HSM | Hardware Security Module | 硬件安全模块 |
| DTC | Diagnostic Trouble Code | 诊断故障码 |
| ASIL | Automotive Safety Integrity Level | 汽车安全完整性等级 |
| FTS5 | Full-Text Search 5 | SQLite 全文检索引擎 |
| IVF-PQ | Inverted File with Product Quantization | FAISS 向量索引类型 |

### 附录B：参考文献

1. Atkinson, R.C., & Shiffrin, R.M. (1968). Human memory: A proposed system and its control processes.
2. Baddeley, A.D., & Hitch, G. (1974). Working memory.
3. Ebbinghaus, H. (1885). Memory: A Contribution to Experimental Psychology.
4. Josselyn, S.A., & Tonegawa, S. (2020). Memory engrams: Recalling the past and imagining the future. Science.
5. Ester, M., et al. (1996). A Density-Based Algorithm for Discovering Clusters in Large Spatial Databases with Noise. KDD-96.
6. ISO 26262:2018 Road vehicles — Functional safety.
7. ISO 21434:2021 Road vehicles — Cybersecurity engineering.
8. GDPR (EU) 2016/679 General Data Protection Regulation.

### 附录C：版本历史

| 版本 | 日期 | 变更说明 |
|------|------|---------|
| v1.0 | 2026-02-16 | 初始版本，融合 2.0~7.0 全版本精华 |

---

**文档结束**

> **NeuroMem-AI Ultimate = 人类记忆科学 × 记忆印迹理论 × 座舱场景工程 × 车规安全**
>
> 让每一辆车，都拥有一个**记得住、想得起、说得清、守得住**的记忆伙伴。
