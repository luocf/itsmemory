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

---

## 2. 适配器与可插拔后端

实现：`benchmarks/robot/itsme_adapter.py`

```python
from itsme_adapter import recognize_persons, persona_to_rco_user_patch, load_itsme_backend

cards = recognize_persons(scene_hint="小丽")
patch = persona_to_rco_user_patch(cards[0])
```

环境变量：

```bash
# 默认 mock
export NEUROMEM_ITSME_BACKEND=mock

# 仓库内厂商示例（可直接跑）
export NEUROMEM_ITSME_BACKEND=module:itsme_plugins.example_vendor_sdk:create_backend

# 生产：指向工厂函数，返回带 recognize() 的对象
export NEUROMEM_ITSME_BACKEND=module:my_company.itsme_plugin:create_backend
```

示例实现：`benchmarks/robot/itsme_plugins/example_vendor_sdk.py`  
工厂必须产出 `PersonaCard` 列表；`recognize_persons` 会再跑 `assert_no_embeddings`。

RCO：`rco_builder.build_rco(..., face_id=..., passenger_details=...)`  
剧本：`agent_scenarios/08_faceid_itsme_binding.json`

---

## 3. 验收

```bash
./scripts/run_robot_precommit_gate.sh
# contracts: itsme_* / faceid_* / rco_face_id_opaque / rco_no_face_embedding
```

---

## 4. 非目标

- 不在 NeuroMem 内做人脸检测/训练  
- 不把 itsme 进程嵌进 `neuromem_server`  

*维护：SDK 变更只改 backend 插件，不改记忆内核。*
