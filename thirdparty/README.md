## NeuroMem-AI Third-Party Dependencies

### Dependency Matrix

| Library | Version | License | Purpose | Status |
|---------|---------|---------|---------|--------|
| SQLite3 | 3.39+ | Public Domain | EMU/SMK/Skill/Profile 持久化存储 + FTS5 全文检索 | ✅ homebrew |
| OpenSSL | 3.0+ | Apache-2.0 | AES-256-GCM 加密 + HMAC 签名 | ✅ homebrew |
| nlohmann/json | 3.11+ | MIT | UCO JSON 解析 | ✅ homebrew |
| protobuf | 32.0+ | BSD-3 | gRPC 序列化 | ✅ homebrew |
| FAISS | 1.7.4+ | MIT | IVF-PQ 向量近似检索 | ⏳ stub (暴力搜索) |
| spdlog | 1.12+ | MIT | 高性能日志 | ⏳ stub (自定义 Logger) |
| gRPC | 1.56+ | Apache-2.0 | RPC 服务接口 | ⏳ stub (standalone) |
| GoogleTest | 1.14+ | BSD-3 | 单元测试框架 | ⏳ 待安装 |

### macOS (Homebrew) 安装

```bash
# 已安装的依赖
brew install sqlite openssl@3 nlohmann-json protobuf

# 需要网络环境安装的依赖 (使用国内镜像)
# 设置 homebrew 国内镜像:
export HOMEBREW_BREW_GIT_REMOTE="https://mirrors.ustc.edu.cn/brew.git"
export HOMEBREW_CORE_GIT_REMOTE="https://mirrors.ustc.edu.cn/homebrew-core.git"
export HOMEBREW_BOTTLE_DOMAIN="https://mirrors.ustc.edu.cn/homebrew-bottles"

brew install spdlog googletest grpc
brew install faiss  # 或 pip install faiss-cpu 后手动配置
```

### CMake 配置

CMake 会自动检测 Homebrew 前缀并配置依赖路径。未找到的依赖会自动降级为 stub 实现。

```bash
mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(sysctl -n hw.ncpu)
```

### Stub 降级策略

| 依赖 | Stub 宏 | 降级行为 |
|------|---------|---------|
| SQLite3 | `NEUROMEM_SQLITE_STUB` | 跳过 FTS5 完整性检查 |
| OpenSSL | `NEUROMEM_OPENSSL_STUB` | 使用内置简化加密 |
| FAISS | `NEUROMEM_FAISS_STUB` | 使用暴力向量搜索 |
| spdlog | `NEUROMEM_SPDLOG_STUB` | 使用自定义 Logger |
| nlohmann/json | `NEUROMEM_JSON_STUB` | 使用手写 JSON 解析器 |
| gRPC | `NEUROMEM_GRPC_STUB` | 独立模式运行 |
