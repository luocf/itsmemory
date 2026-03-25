# NeuroMem-AI Ultimate：开发者快速上手指南

**文档编号：** NM-AI-ULT-QS-20260223  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**发布日期：** 2026年2月23日  
**版本：** v1.0  
**关联文档：** 01-架构设计方案、10-架构设计蓝图、11-规划与实施方案

---

## 第一章 环境准备

### 1.1 系统要求

| 项目 | 最低要求 |
|------|---------|
| **操作系统** | macOS 12+ / Ubuntu 20.04+ / QNX 7.1 (SA8650P) |
| **编译器** | Clang 16+ 或 GCC 12+ |
| **CMake** | 3.16+ |
| **C++ 标准** | C++17 |
| **RAM** | 开发机 8GB+，目标设备 95MB 限制 |

### 1.2 依赖安装（macOS）

```bash
# 必需依赖
brew install cmake sqlite openssl@3

# 可选依赖（按需安装）
brew install grpc protobuf    # gRPC 支持
brew install spdlog            # 结构化日志
brew install nlohmann-json     # JSON 解析
brew install grpcurl           # gRPC 测试工具

# 所有可选依赖均可 stub 降级，不安装也能编译运行
```

### 1.3 依赖安装（Ubuntu）

```bash
sudo apt-get update
sudo apt-get install -y \
    build-essential cmake \
    libsqlite3-dev libssl-dev \
    libgrpc++-dev protobuf-compiler-grpc \
    libspdlog-dev nlohmann-json3-dev
```

---

## 第二章 编译与运行

### 2.1 基础编译（无可选依赖）

```bash
cd ~/Desktop/workspace/2026工程/iMemStone

# 配置（所有可选依赖自动 stub 降级）
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

# 编译
cmake --build build -j$(sysctl -n hw.ncpu)

# 运行
./build/neuromem_server
```

### 2.2 带 Introspection Dashboard 编译

```bash
# 配置时启用内省仪表盘
cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DNEUROMEM_ENABLE_INTROSPECTION=ON

# 编译
cmake --build build -j$(sysctl -n hw.ncpu)

# 使用开发配置文件运行（自动启用 Dashboard）
./build/neuromem_server -c config/neuromem-dev.conf
```

启动后访问 **http://127.0.0.1:9090** 即可打开实时内省仪表盘。

### 2.3 一键脚本

```bash
# 给脚本加执行权限（首次）
chmod +x scripts/build_and_run.sh scripts/test_grpc.sh

# 基础编译运行
./scripts/build_and_run.sh

# 带 Introspection Dashboard
./scripts/build_and_run.sh --introspection

# 清理重编译 + Dashboard
./scripts/build_and_run.sh --introspection --clean
```

### 2.4 CMake 编译选项一览

| 选项 | 默认值 | 说明 |
|------|--------|------|
| `NEUROMEM_USE_GRPC` | OFF | 启用 gRPC 支持（需 protobuf + grpc） |
| `NEUROMEM_ENABLE_INTROSPECTION` | OFF | 启用运行时内省仪表盘 |
| `NEUROMEM_BUILD_TESTS` | OFF | 编译单元测试 |
| `NEUROMEM_BUILD_BENCHMARKS` | OFF | 编译性能基准测试 |
| `NEUROMEM_ENABLE_SANITIZERS` | OFF | 启用 ASan/UBSan |
| `NEUROMEM_USE_HSM` | OFF | 启用硬件安全模块 |

---

## 第三章 运行与配置

### 3.1 命令行参数

```bash
./build/neuromem_server [选项]

选项：
  -c, --config <path>    配置文件路径（默认: /etc/neuromem/neuromem.conf）
  -a, --adapter <name>   OEM 适配器: default, sa8650p（默认: default）
  -h, --help             显示帮助信息
```

### 3.2 数据目录

| 平台 | 默认数据目录 | 说明 |
|------|-------------|------|
| **Linux** (嵌入式) | `/data/neuromem_secure` | 生产环境标准路径 |
| **macOS** (开发) | `~/neuromem_data` | 自动 fallback，无需 sudo |

启动时自动创建以下子目录：

```
~/neuromem_data/
├── indexes/          # FTS5、FAISS、指纹索引
├── audit/            # 审计日志
├── encrypted/        # 加密存储（EMU/SMK）
└── keys/             # HMAC 密钥
```

### 3.3 配置文件

开发环境使用 `config/neuromem-dev.conf`：

```bash
./build/neuromem_server -c config/neuromem-dev.conf
```

关键配置段说明：

| 配置段 | 说明 |
|--------|------|
| `[general]` | 端口、日志级别、数据目录 |
| `[introspection]` | 内省仪表盘开关、端口、追踪选项 |
| `[resource_limits]` | RAM 限制、Watchdog 间隔、EMU 缓存大小 |
| `[car_retrieval]` | 检索权重（指纹/关键词/向量）、超时 |
| `[engram_lifecycle]` | 记忆强度初始化、衰减参数 |
| `[forgetting]` | 遗忘调度时间、TTL 配置 |

---

## 第四章 功能验证

> **当前状态说明：** gRPC server 当前为 stub 模式（`NEUROMEM_USE_GRPC=OFF`），不真正监听端口。
> 推荐使用 **方式一（C++ 集成测试）** 或 **方式二（Dashboard API 测试）** 进行功能验证。
> 启用真实 gRPC 后可使用 **方式三（grpcurl 测试）**。

### 4.1 方式一：C++ 集成测试（推荐）

直接调用 `NeuroMemService` 内部 API，端到端验证全部 11 个接口，无需 gRPC 依赖。

```bash
# 编译（需启用测试）
cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DNEUROMEM_BUILD_TESTS=ON

cmake --build build -j$(sysctl -n hw.ncpu)

# 运行集成测试
./build/test/neuromem_integration
```

测试覆盖 **10 个测试套件**：

| 测试套件 | 验证内容 |
|---------|---------|
| **Service Initialization** | 初始化后系统健康状态 |
| **Trip Lifecycle** | OnTripStart → OnTripEnd 完整流程 |
| **ProcessContext** | 气候/音乐/导航 3 种场景 + 无效 UCO 错误处理 |
| **RetrieveMemory** | 关键词检索、空查询边界 |
| **GetMemorySummary** | EMU/SMK/Skill 计数 |
| **ProvideFeedback** | ACCEPTED/REJECTED + 不存在 EMU 的容错 |
| **Diagnostics & Status** | 系统状态 + 诊断条目 |
| **RebuildIndexes** | ALL/FTS/VECTOR/FINGERPRINT 四种索引重建 |
| **GDPR Compliance** | ExportSnapshot（匿名化）+ ClearMemories |
| **End-to-End Scenario** | 模拟完整驾驶会话（开始→交互→检索→反馈→结束） |

测试完成后自动清理测试数据目录。

### 4.2 方式二：Dashboard API 测试

服务运行中时，通过 HTTP 验证 Introspection Dashboard 的所有 API 端点。

```bash
# 前提：服务已启动且启用了 Introspection
./scripts/build_and_run.sh --introspection

# 另开终端，运行 Dashboard API 测试
chmod +x scripts/test_dashboard_api.sh
./scripts/test_dashboard_api.sh

# 指定地址
./scripts/test_dashboard_api.sh 127.0.0.1:9090
```

测试覆盖的端点：

| 测试套件 | 端点 |
|---------|------|
| **Dashboard Pages** | `/`, `/static/dashboard.css`, `/static/dashboard.js` |
| **System Overview API** | `/api/v1/overview`, `/api/v1/topology`, `/api/v1/metrics`, `/api/v1/memory`, `/api/v1/dataflow` |
| **Trace API** | `/api/v1/traces`, `/api/v1/traces?type=...&limit=...` |
| **Configuration API** | `POST /api/v1/config/tracing` |
| **Error Handling** | 404 Not Found |

### 4.3 方式三：gRPC 接口测试（需启用 gRPC）

**前提：** 安装 gRPC 依赖并以 `NEUROMEM_USE_GRPC=ON` 编译，安装 `grpcurl`。

```bash
# 编译（启用 gRPC）
cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DNEUROMEM_USE_GRPC=ON \
    -DNEUROMEM_ENABLE_INTROSPECTION=ON

cmake --build build -j$(sysctl -n hw.ncpu)

# 启动服务
./build/neuromem_server -c config/neuromem-dev.conf

# 另开终端，运行 gRPC 测试（brew install grpcurl）
chmod +x scripts/test_grpc.sh
./scripts/test_grpc.sh
./scripts/test_grpc.sh localhost:50051
```

测试覆盖的接口：

| 测试套件 | 接口 |
|---------|------|
| **系统操作** | GetSystemStatus, GetDiagnostics, RebuildIndexes |
| **行程生命周期** | OnTripStart, OnTripEnd |
| **核心记忆操作** | ProcessContext (×2), RetrieveMemory, GetMemorySummary |
| **反馈循环** | ProvideFeedback |
| **GDPR 合规** | ExportSnapshot, ClearMemories |

### 4.4 手动 gRPC 调用示例

```bash
# 查看系统状态
grpcurl -plaintext -import-path proto -proto neuromem.proto \
    -d '{}' localhost:50051 neuromem.NeuroMemService/GetSystemStatus

# 发送上下文（模拟用户说"设置温度22度"）
grpcurl -plaintext -import-path proto -proto neuromem.proto \
    -d '{
        "uco_json": "{\"version\":\"3.0\",\"parsed_action\":\"set_temperature\",\"raw_text\":\"设置温度22度\",\"geo_cluster\":\"home\",\"time_of_day\":\"afternoon\",\"cabin_temperature\":25.0}",
        "request_id": "manual_test_001"
    }' localhost:50051 neuromem.NeuroMemService/ProcessContext

# 检索记忆
grpcurl -plaintext -import-path proto -proto neuromem.proto \
    -d '{"query": "温度设置", "user_id": "test_user", "max_results": 3}' \
    localhost:50051 neuromem.NeuroMemService/RetrieveMemory

# 查看记忆摘要
grpcurl -plaintext -import-path proto -proto neuromem.proto \
    -d '{"user_id": "test_user"}' \
    localhost:50051 neuromem.NeuroMemService/GetMemorySummary
```

### 4.5 Introspection Dashboard

编译时启用 `NEUROMEM_ENABLE_INTROSPECTION=ON`，配置文件中设置 `enabled = true`：

```
[introspection]
enabled = true
http_port = 9090
```

启动后访问：

| URL | 说明 |
|-----|------|
| `http://127.0.0.1:9090` | 主仪表盘页面 |
| `http://127.0.0.1:9090/api/v1/overview` | 系统概览 JSON |
| `http://127.0.0.1:9090/api/v1/topology` | 组件拓扑 JSON |
| `http://127.0.0.1:9090/api/v1/traces` | 数据流追踪列表 |
| `http://127.0.0.1:9090/api/v1/metrics` | 实时指标 JSON |
| `http://127.0.0.1:9090/api/v1/memory` | 内存使用详情 |
| `http://127.0.0.1:9090/api/v1/events` | SSE 实时事件流 |

---

## 第五章 项目结构

```
iMemStone/
├── CMakeLists.txt              # 构建配置
├── config/
│   └── neuromem-dev.conf       # 开发环境配置
├── proto/
│   └── neuromem.proto          # gRPC 接口定义（11个接口）
├── scripts/
│   ├── build_and_run.sh        # 一键编译运行
│   ├── test_grpc.sh            # gRPC 功能验证（需启用 gRPC）
│   └── test_dashboard_api.sh   # Dashboard HTTP API 验证
├── test/
│   ├── integration_test.cpp    # C++ 集成测试（直接调用 Service API）
│   ├── benchmark/              # 四大基准测试适配器
│   ├── performance/            # 性能测试
│   ├── stress/                 # 压力测试
│   └── security/               # 安全审计 + 渗透测试 + 合规测试
├── docs/                       # 设计文档
├── src/
│   ├── main.cpp                # 服务入口
│   ├── common/                 # 公共层（Config, Logger, Metrics, Timer）
│   ├── core/
│   │   ├── perceptual_cache/   # 感知层（UCO验证→噪声过滤→注意力门控→快照）
│   │   ├── working_memory/     # 工作层（多尺度摘要→中央执行）
│   │   └── long_term_memory/   # 长时记忆（加密存储、技能库、用户画像）
│   ├── engine/
│   │   ├── engram_lifecycle/   # 引擎①：记忆印迹生命周期（EMU→SMK→Skill）
│   │   ├── car_retrieval/      # 引擎②：CAR混合检索（指纹+FTS5+FAISS）
│   │   ├── forgetting/         # 引擎③：遗忘管理（衰减+合规清除）
│   │   ├── meta_memory/        # 引擎④：元记忆（置信度+冲突检测）
│   │   └── index_healer.*      # 索引自愈机制
│   ├── security/               # 安全总线（隐私控制、行程固化、HMAC、审计）
│   ├── service/                # gRPC 服务层
│   ├── oem/                    # OEM 适配器（default / SA8650P）
│   └── introspection/          # 运行时内省仪表盘（可选）
└── build/                      # 编译输出
```

---

## 第六章 常见问题

### Q1: macOS 上 `/data` 目录只读怎么办？

不需要处理。程序在 macOS 上自动使用 `~/neuromem_data` 作为数据目录，启动时自动创建所有子目录。

### Q2: 启动时看到 "Config file not found" 警告？

正常现象。默认配置路径是 `/etc/neuromem/neuromem.conf`，本地开发时不存在该文件，程序会使用内置默认值。如需自定义配置：

```bash
./build/neuromem_server -c config/neuromem-dev.conf
```

### Q3: 启动时看到 "Key file not found, generating random keys" 警告？

正常现象。开发模式下 HMAC 密钥自动随机生成，不影响功能。生产环境需配置 HSM 或预置密钥文件。

### Q4: 如何清理数据重新开始？

```bash
rm -rf ~/neuromem_data
# 重新启动服务会自动重建目录和索引
```

### Q5: 如何切换到 SA8650P 适配器？

```bash
./build/neuromem_server -a sa8650p
```

### Q6: 编译时如何启用所有可选功能？

```bash
cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DNEUROMEM_USE_GRPC=ON \
    -DNEUROMEM_ENABLE_INTROSPECTION=ON \
    -DNEUROMEM_BUILD_TESTS=ON \
    -DNEUROMEM_ENABLE_SANITIZERS=ON
```

### Q7: 日志太多怎么办？

健康检查日志已做节流处理：
- 索引健康检查结果：首次打印 INFO，之后每 60 秒一次
- 主循环健康检查：每 30 秒一次，失败时只打一次 WARN（抑制重复）
- "file not found" 类日志：已降为 DEBUG 级别

### Q8: 如何查看服务的实时状态？

三种方式：
1. **gRPC**: `GetSystemStatus` 接口
2. **Dashboard**: `http://127.0.0.1:9090`（需启用 Introspection）
3. **日志**: 启动日志中包含所有组件初始化状态

---

## 第七章 开发工作流

### 7.1 日常开发流程

```bash
# 1. 修改代码
# 2. 增量编译（通常 5-10 秒）
cmake --build build -j$(sysctl -n hw.ncpu)

# 3. 运行集成测试（无需启动服务）
./build/test/neuromem_integration

# 4. 或者启动服务 + Dashboard 测试
./build/neuromem_server -c config/neuromem-dev.conf
# 另开终端
./scripts/test_dashboard_api.sh
```

### 7.2 完整重编译

```bash
./scripts/build_and_run.sh --clean --introspection
```

### 7.3 代码质量检查

```bash
# 内存泄漏检测（需启用 Sanitizers）
cmake -S . -B build -DNEUROMEM_ENABLE_SANITIZERS=ON
cmake --build build -j$(sysctl -n hw.ncpu)
./build/neuromem_server  # ASan 会自动报告泄漏
```
