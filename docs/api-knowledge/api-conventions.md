# init API设计与变更约束

新增或修改本模块API前必读。本页是**API层面的模块铁律**；通用编码约束见 [../knowledge/coding-standards.md](../knowledge/coding-standards.md)，不重复。

> 源码基线：`70f661a5fc6c4b5fb5d5b1205758d96f8720ca12`（基线日期：2026-11-23）。
> 本页规则必须从当前代码/构建配置中核实得出；社区通用规范仅在与本仓实际一致时引用。

## 命名与风格

- 导出符号命名：C API沿用既有前缀家族——参数族 Get/Set/Wait/Watch + Parameter；服务控制族 ServiceControl*/ServiceSetReady/ServiceWaitForStatus*（6符号，`interfaces/innerkits/include/service_control.h`）；fd托管族 ServiceGetFd/ServiceSaveFd（`interfaces/innerkits/include/fd_holder.h`）；服务状态订阅 ServiceWatchForStatus（`interfaces/innerkits/include/service_watcher.h`，libbeget_proxy）；循环族 LE_*；容器族 OH_HashMap*/OH_List*；钩子族 HookMgr*；模块族 ModuleMgr*；C API族 OH_*。新API必须归入对应家族，不得新造前缀。JS 面（NAPI 模块）命名见各模块跨仓 d.ts（@ohos.deviceInfo / @ohos.systemParameterEnhance / @ohos.boardInfo 等）；服务控制无 JS API（sdk-js 无对应 d.ts，实测）。
- 头文件放置：对外承诺的声明必须位于 `interfaces/innerkits/include`（含 param/syspara/token/fs_manager 子目录）、`interfaces/innerkits` 各实现子目录的独立头（如 `interfaces/innerkits/control_fd/control_fd.h`）或 `interfaces/kits`（应用面）；服务内部头不得迁入innerkits（依赖方向铁律见 [../knowledge/architecture.md](../knowledge/architecture.md)）。
- 导出即登记：新增导出符号必须同时修改对应符号清单文件——libbegetutil→ `interfaces/innerkits/libbegetutil.versionscript`、libsystemparam→ `interfaces/innerkits/libsystemparam.versionscript`、libbeget_proxy→ `interfaces/innerkits/libbeget_proxy.versionscript`、C API→ kits/syscap 符号清单文件（由 `interfaces/kits/syscap/BUILD.gn` 指向）、插件stub→ `interfaces/innerkits/init_module_engine/stub/libinit.stub.json`。漏登=符号不可链（默认local:*）。

## 错误码

- 对外d.ts错误码（-14700101~-14700105）冻结于 `interfaces/innerkits/include/syspara/sysparam_errno.h`，新码追加不占用既有值；应用侧含义与跨仓d.ts一致。
- 内部PARAM_CODE族（`interfaces/innerkits/include/param/init_param.h`，100~117及DAC_RESULT 1000~1002）追加不复用、不重排。
- INIT_服务错误码族以XX宏表维护（`interfaces/innerkits/include/init_error.h` 的 INIT_ERRNO_MAP），新增项在宏表追加一行（枚举值随表序自动分配，禁止中间插入）。
- C接口惯例：0成功；负值错误；字符串getter失败NULL；bool型仅用于状态查询（如 IsEnableSeccomp）。新增API须写明返回值语义（受理还是完成）。
- 应用面标准码：401（参数非法）/ 201（权限拒绝）用于应用 C API/JS 面（BOARD_INFO_INVALID_PARAM_CODE / BOARD_INFO_PERMISSION_DENIED_CODE，`interfaces/innerkits/include/syspara/parameter.h`），与跨仓 d.ts 错误语义一致。

## 权限与安全

- 参数写权限：新参数前缀必须配DAC行（`services/etc/param/ohos.para.dac`，格式属主:属组:权限[:int]）；三方应用默认仅get/watch——**放宽DAC=提权，属安全评审项**（AGENTS红线）。
- 服务控制面：`startup.service.ctl` 与 `startup.device.ctl` 前缀权限行不得弱化（servicectrl/powerctrl组）。
- C API/NAPI权限：需要应用权限的接口在头文件以permission注释声明（如 `interfaces/kits/syscap/include/deviceinfo.h` 的 ohos.permission.ACCESS_DISK_PHY_INFO），错误码201。
- fd安全：fd_holder API（ServiceGetFd / ServiceSaveFd，导出符号见 `interfaces/innerkits/libbegetutil.versionscript`）仅允许托管本服务自己的 fd，服务侧校验调用方身份（跨服务托管被拒）；sandbox JSON 的 mount-bind 属配置契约（无 API 涉及），由"配置格式"条目与配置声明格式组（A8）承载，不在此展开。
- 敏感信息：UDID/Serial/Token/diskSN类标识不得进普通日志（AGENTS/日志规范）；dump输出按dump_level声明收敛。涉及 API：GetDevUdid、GetSerial、AclGet* 族、OH_GetOdid、OH_GetDiskSN、OH_BoardInfo_GetBoardSn、ReadToken（非导出，产品侧）及 dump 类命令。

## 兼容性与版本

- **符号边界（本仓最严格约束）**：三个versionscript + kits/syscap 符号清单 + libinit.stub.json 是导出面的唯一真值。既有符号的签名/语义/返回值/错误码变更须兼容性评审（AGENTS明确列为Do-not规则）；删除导出符号=破坏innerapi_tags（libbegetutil/libsystemparam标 chipsetsdk_sp+platformsdk，kits/syscap 库属应用C API类）。
- **IPC与IDL**：`interfaces/innerkits/IDeviceInfo.idl`、`services/param/watcher/IWatcherManager.idl`、`services/param/watcher/IWatcher.idl` 变更需两侧（proxy/stub生成物）同步重生成并全量编译；方法不得删改签名，新增方法追加在接口尾部。
- **SA ID同步点**：3901/3902登记两处——本仓sa_profile（`services/param/watcher/sa_profile/param_watcher.json`、`device_info/etc/3902.json`）与跨仓samgr `system_ability_definition.h`（ID常量 PARAM_WATCHER_DISTRIBUTED_SERVICE_ID / SYSPARAM_DEVICE_SERVICE_ID）；新增SA需两侧同步申请。跨仓面看护以仓评审边界为准：d.ts/sdk 声明经 interface 仓评审流程（具体归属以该仓评审规则为准，该仓无 CODEOWNERS 佐证）、SA ID 常量文件在 samgr 仓内（变更经其评审）、seccomp 插件及策略基线归**程序访问控制**责任田（变更经其评审并知会受影响服务方）——本仓侧变更需同步知会对应仓/受影响方；非本仓责任田的插件/子库按内网责任田归属梳理标注：seccomp/encaps→程序访问控制（文件及目录动态访问控制）、module_update→升级服务（部件独立更新）、libfs_hvb 与 dm_verity→hisi安全、libfs_dm→本仓。
- **bootstage枚举**：INIT_BOOTSTAGE值冻结（插件按数值注册），新阶段值追加不重排。
- **C API/公共API**：d.ts在跨仓interface/sdk_c，本仓头文件@since标注须与d.ts一致；新增C API符号须同时登记 kits/syscap 符号清单文件并走API评审。
- **配置格式**：cfg/para/sandbox/ueventd.config字段是新旧镜像共存的启动契约——删除字段或变更语义需评估OTA升级路径；参数加载优先级 system < chipset < sys_prod < chip_prod（对应系统/芯片/系统产品/芯片产品组件目录）不得调整（AGENTS ask-before规则）。

## syscap与产品适配

- C API/NAPI设备信息面声明 SystemCapability.Startup.SystemInfo（`interfaces/kits/syscap/include/deviceinfo.h` 各注释）；新增对外接口须带syscap声明。
- 标准系统专用面（seccomp、control_fd、taihe等）在BUILD.gn以 `!defined(ohos_lite)` 条件隔离；lite侧路径（`services/etc_lite` 等）勿混入标准面API。
- 产品可变数据（token、部分设备标识）经HAL适配（`interfaces/hals/utils/token/hal_token.c`、`interfaces/hals/utils/sys_param/hal_sys_param.c`），不得在公共头中硬编码产品值。

## DFX要求

- 事件定义：`services/modules/sysevent/init_events.yaml`（bundle.json hisysevent_config指向）；新增关键路径事件（服务启动失败、挂载失败、参数越权等）先在yaml登记。
- 日志：沿 [../knowledge/glossary.md](../knowledge/glossary.md) 日志体系（INIT_LOG*宏与分模块标签，实现于 `services/log`）；新模块日志宏按既有模式（log.h模板）生成，级别遵循 persist.init.debug.loglevel 调试通道。
- dump：新增服务诊断信息须接入 dump_service 通道（`services/begetctl/dump_service.c` 注册），供begetctl消费。

## 变更检查清单

### 新增API

- [ ] 声明位置符合"命名与风格"规则；归入既有符号家族与头文件分区
- [ ] 符号已登记对应符号清单（versionscript / kits/syscap 符号清单 / libinit.stub.json）
- [ ] 错误码已在 `interfaces/innerkits/include/syspara/sysparam_errno.h` 或 `interfaces/innerkits/include/param/init_param.h` 或 `interfaces/innerkits/include/init_error.h` 追加
- [ ] 权限/DAC行/syscap/适配范围已评估并声明（参数DAC、应用权限201、lite隔离）
- [ ] 模块特有同步点已核对：SA ID两处登记、IDL两侧再生成、INIT_BOOTSTAGE枚举追加、bundle.json hisysevent
- [ ] 单测/接口测试已新增（`test/unittest` 对应子目录；fuzz：`test/fuzztest`）
- [ ] [api-inventory.md](api-inventory.md) 与 [init-Api.md](init-Api.md) 已同步新条目

### 修改API

- [ ] 签名/语义/返回值变化的影响域已核对（消费者视图中的已知消费方；innerapi_tags面）
- [ ] 兼容性评估完成（versionscript冻结面、d.ts一致、IDL两侧Proxy/Stub同步）
- [ ] 错误码/枚举仅追加（PARAM_CODE、INIT_ERRNO_MAP、INIT_BOOTSTAGE、IPC接口序）
- [ ] 相关知识条目已更新到新语义（本目录与 [../knowledge/](../knowledge/) 对应文档）

### 删除/废弃API

- [ ] 消费方已确认（全树grep符号+innerapi_tags面评审）；deprecated标注与替代说明已给出
- [ ] 符号从对应versionscript/map/stub清单移除与代码删除**同一合入**（避免清单与产物漂移）
- [ ] [api-inventory.md](api-inventory.md) 稳定性边界声明未违反（cfg/para格式无镜像兼容问题）
