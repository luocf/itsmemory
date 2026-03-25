# 基准测试实时可视化使用说明

## 概述

NeuroMem-AI Runtime Dashboard 提供了基准测试的实时可视化功能，可以在 Web 界面中查看测试进度、结果和召回详情。

## 快速开始

### 1. 启动 Dashboard Server

在终端中运行：

```bash
cd benchmarks
python dashboard_server.py
```

Server 将在 `http://localhost:8000` 启动。

### 2. 打开 Dashboard

在浏览器中访问：`http://localhost:8000`

### 3. 运行基准测试

#### 方式一：通过 Dashboard 界面

1. 点击页面右上角的 **"运行测试"** 按钮
2. 测试将自动在后台运行
3. 实时查看测试进度和结果

#### 方式二：通过命令行运行

在另一个终端中运行：

```bash
# 运行所有测试
python run_enhanced_benchmarks.py --endpoint localhost:50051 --suite all --data-dir ../data/benchmarks

# 运行单个测试
python run_enhanced_benchmarks.py --endpoint localhost:50051 --suite longmemeval --data-dir ../data/benchmarks
```

## 支持的基准测试

Dashboard 支持以下四个基准测试的实时可视化：

1. **LoCoMo** - 长上下文记忆评估
   - 目标：Top-3 排名
   - 指标：overall_score

2. **LongMemEval** - 知识更新与时序推理
   - 目标：≥ 0.80
   - 指标：overall_score

3. **HaluMem** - 幻觉抑制
   - 目标：≥ 0.85
   - 指标：recall

4. **PersonaMem** - 深度个性化
   - 目标：≥ 0.70
   - 指标：overall_score

## Dashboard 功能

### 实时进度

- 显示每个基准测试的进度条
- 实时更新测试状态

### 结果展示

- 四个测试的分数卡片
- 综合评分图表
- 目标达成状态（✓ / ✗）

### 召回详情

- 实时显示查询详情
- 展示预期结果和实际召回结果
- 标记匹配状态

### 用户画像

- 展示 PersonaMem 测试中的用户画像信息
- 显示用户偏好和基本信息

## 技术架构

### 数据流

```
Benchmark Runner → WebSocket → Dashboard UI
     ↓                        ↓
  send_progress()      broadcast_message()
     ↓                        ↓
  HTTP API              WebSocket Clients
```

### 关键组件

- **dashboard_server.py**: FastAPI + WebSocket 服务器
- **dashboard.html**: 前端可视化界面
- **run_enhanced_benchmarks.py**: 基准测试运行器（支持 callback）

### API 端点

- `GET /`: Dashboard HTML 页面
- `GET /api/results`: 获取最新测试结果
- `POST /api/progress`: 更新测试进度
- `POST /api/result`: 更新测试结果
- `POST /api/retrieval`: 更新召回详情
- `WebSocket /ws/benchmark`: 实时 WebSocket 连接

## 配置

### 修改端口

```bash
python dashboard_server.py --port 9000
```

### 修改主机

```bash
python dashboard_server.py --host 127.0.0.1
```

## 故障排除

### 无法连接到 Dashboard

1. 确认 Dashboard Server 正在运行
2. 检查端口是否被占用
3. 查看浏览器控制台错误信息

### 测试进度不更新

1. 确认使用 `run_enhanced_benchmarks.py` 运行测试
2. 检查 Dashboard Server 日志
3. 确认 WebSocket 连接正常

### 测试结果不显示

1. 等待测试完成
2. 刷新浏览器页面
3. 检查 `/api/results` 端点返回数据

## 注意事项

1. Dashboard Server 和 Benchmark Runner 需要同时运行
2. 确保 NeuroMem 服务（gRPC）正常运行
3. 测试数据文件必须存在于指定目录
4. WebSocket 连接会自动重连（断开后 3 秒重试）
