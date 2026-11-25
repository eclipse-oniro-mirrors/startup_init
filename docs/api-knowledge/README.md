# init API知识库

面向SDD需求开发的API知识导航，回答四类问题：本模块**提供哪些API**、每个API的**契约与约束**、典型需求场景**如何组合API**、新增/修改API要遵守**什么规范**。模块内部实现机制见兄弟目录 [knowledge/](../knowledge/) ——两者互补：knowledge解释"内部怎么实现"，本目录解释"API怎么用、怎么改"。

> 源码基线：`70f661a5fc6c4b5fb5d5b1205758d96f8720ca12`（基线日期：2026-11-23）。
> 代码路径均相对仓根解析；文档与源码冲突时以源码为准，并应同步更新本目录文档。

## 按问题路由

| 问题 | 先读 |
|---|---|
| 本模块对外有哪些API面？各面的消费者与稳定性？ | [API清单](api-inventory.md) |
| 某个API的签名、语义、错误码、线程与权限约束？ | [API实体知识](init-Api.md) |
| 一类需求场景应组合哪些API？用法骨架是什么？ | [API场景用法](init-Api-Usage.md) |
| 新增/修改API的命名、错误码、兼容性与评审要求？ | [API设计与变更约束](api-conventions.md) |

## 领域速查（本模块特点）

- init 是南向**最宽API面**模块：26个API组横跨进程内C库（libbegetutil族）、SA IPC（3901/3902）、C API/NAPI/CJ/Taihe、CLI与配置声明六类。
- 导出符号边界以符号清单为唯一真值：`interfaces/innerkits/libbegetutil.versionscript`、`interfaces/innerkits/libsystemparam.versionscript`、`interfaces/innerkits/libbeget_proxy.versionscript`、`interfaces/kits/syscap/deviceinfo_ndk.map`、`interfaces/innerkits/init_module_engine/stub/libinit.stub.json`。 <!-- wordstool:ignore -->
- 跨进程面只有本地socket与两个SA（param_watcher 3901、deviceinfoservice 3902）；新增IPC通道属架构红线（见 [../knowledge/architecture.md](../knowledge/architecture.md)）。

## 与其余知识的关系

| 依赖 | 说明 |
|---|---|
| [docs/knowledge/](../knowledge/) | 术语表、架构、业务实体与技术机制；本目录涉及其术语时直接链接，不重复定义 |
| AGENTS.md | 代码修改的路由入口；本目录可作为其"知识路由"的api-knowledge补充章节 |
| bundle.json / ohos.build | API面的事实来源之一；清单以 interfaces 实际目录为准，声明与目录不一致时注明差异（当前bundle.json api段为空，以 `interfaces/` 实际扫描为准） |

## 维护规则

- **变更同步**：新增/修改/删除API（头文件、IDL、d.ts、IPC接口码、配置格式）的代码合入时，同步更新对应条目；[API清单](api-inventory.md)每个大版本后复查一次。
- **基线更新**：整目录重新生成时刷新源码基线与生成日期。
- **禁止编造**：所有条目必须落到真实代码路径；无法定位来源的写"待核实"并说明原因，不得臆测。
