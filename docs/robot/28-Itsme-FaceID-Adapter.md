# itsme FaceID 适配（身份进记忆，向量不进 NeuroMem）

**文档编号：** NM-ROBOT-ITSME-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [23 控制权](./23-Memory-Control-and-Agent-Harness.md)、[27 评测 UI](./27-Eval-Platform-UI.md)

---

## 1. 边界（硬规则）

| 系统 | 负责 | 禁止 |
|------|------|------|
| **itsme** | 人脸识别、特征库、PersonaCard | — |
| **NeuroMem** | 只存 opaque `face_id` + 可选 `display_name` / relationship | **人脸向量 / 图片 / embedding** |

记忆侧用 `face_id` 做人物绑定与召回过滤；生物特征永不入 `data_dir`。

---

## 2. 适配器

实现：`benchmarks/robot/itsme_adapter.py`

```python
from itsme_adapter import PersonaCard, persona_to_rco_user_patch, mock_itsme_recognize

cards = mock_itsme_recognize(scene_hint="小丽")
patch = persona_to_rco_user_patch(cards[0])
# → user.face_id / user.passenger_details（无 embedding）
```

真机替换：`mock_itsme_recognize` → itsme SDK，**返回同一 `PersonaCard` 形状**。

RCO 贯通：`rco_builder.build_rco(..., face_id=..., passenger_details=...)`  
Agent 剧本：`agent_scenarios/08_faceid_itsme_binding.json`

---

## 3. 验收

```bash
./scripts/run_robot_precommit_gate.sh
# automock contracts: itsme_adapter_module / faceid_scenario_present
# Agent harness 含 faceid_itsme_binding
```

Live（可选）：跑 `08` 场景，断言偏好召回含「暗」，且 payload 经 `assert_no_embeddings`。

---

## 4. 非目标

- 不在 NeuroMem 内做人脸检测/训练  
- 不把 itsme 进程嵌进 `neuromem_server`  
- 不做座舱乘客座位图的完整 FaceID 图数据库（可选后续）

*维护：SDK 字段变更时只改 adapter，不改记忆内核 schema。*
