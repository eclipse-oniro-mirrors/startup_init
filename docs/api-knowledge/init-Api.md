# init API实体知识

按API组组织，每组一张五维表：**接口定义、语义与场景、规格与约束、知识关联、代码与符号**。路径相对仓根；涉及的运行机制细节见 [../knowledge/glossary.md](../knowledge/glossary.md) 与 [../knowledge/init-Technology.md](../knowledge/init-Technology.md)，本页聚焦"对外契约"。

> 源码基线：`70f661a5fc6c4b5fb5d5b1205758d96f8720ca12`（基线日期：2026-11-23）。
> API分组与总览见 [api-inventory.md](api-inventory.md)；只摘录本模块**对外承诺**的方法，内部辅助函数不入本页。导出符号边界以 versionscript/map/stub 文件为准。

## 系统参数读写与等待（syspara C API）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/syspara/parameter.h`（libbegetutil / libsystemparam；后者为独立精简版，见 `interfaces/innerkits/libsystemparam.versionscript`） |
| 关键方法 | `GetParameter(key, def, value, len)` 按key查参数值，查不到返回def；`SetParameter(key, value)` 设置；`WaitParameter(key, value, timeout)` 等待参数值匹配（value可为"*"任意匹配，timeout<=0永久等待）；`FindParameter(key)` 取句柄；`GetParameterName`、`GetParameterValue`、`GetParameterCommitId(handle,…)` 句柄族；`GetSystemCommitId` 全局提交号；类型化读取 `GetIntParameter`、`GetUintParameter`、`GetBoolParameter`；`SaveParameters` 立即落盘持久化参数 |
| 数据类型 | 长度上限：PARAM_NAME_LEN_MAX 96、PARAM_VALUE_LEN_MAX 96、PARAM_CONST_VALUE_LEN_MAX 4096、PARAM_BUFFER_MAX 65536（宏在 `interfaces/innerkits/include/syspara/parameter.h`）；键字符集：小写字母、数字、下划线、点 |
| 获取方式 | 直接函数调用；第一次调用自动完成客户端初始化（InitParameterClient） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 读：共享内存trie直查（不走IPC），查不到返回def且不报错；写/Save：经本地socket发给param服务，返回值表示**执行完成**（同步语义）；Wait：阻塞直至值匹配或超时 |
| 典型调用流程 | 读：取workspace→trie查找→commitId校验→返回值；写：客户端封包→socket发送→param服务DAC/MAC校验→写共享内存→通知订阅者 |
| 前置条件 | param服务已启动（init进程内StartParamService）；key/value满足长度与字符集限制 |
| 后置状态 | Set成功后值立即全局可见；persist.前缀参数周期落盘（可SaveParameters强制）；失败无副作用 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 写参数受DAC（`services/etc/param/ohos.para.dac`）与SELinux标签双重校验；三方应用默认仅get/watch；服务控制类前缀（ohos.servicectrl.等）限system用户组 |
| 错误码 | `interfaces/innerkits/include/syspara/sysparam_errno.h`：EC_SUCCESS 0、EC_FAILURE -1、EC_INVALID -9（参数非法）、EC_SYSTEM_ERR -10（含Wait超时）；对外d.ts错误码 SYSPARAM_NOT_FOUND -14700101、SYSPARAM_INVALID_VALUE -14700102、SYSPARAM_PERMISSION_DENIED -14700103、SYSPARAM_SYSTEM_ERROR -14700104、SYSPARAM_WAIT_TIMEOUT -14700105；env-config 新码族（2026-12-09 核实新增）：SYSPARAM_ENV_CONFIG_FULL -14700106（Appenv 配置条目达 256 上限）、SYSPARAM_INVALID_USERID -14700109（Appenv 调用方 userid 非法）、SYSPARAM_USERID_OUT_OF_RANGE -14700110（显式 userid 超出 [100,999]）；内部码另见 `interfaces/innerkits/include/param/init_param.h` 的 PARAM_CODE 枚举（100起） |
| 线程与并发 | Get族只读共享内存，线程安全；Set走socket可多线程并发；返回字符串的 getter 采用静态缓存指针悬挂：多线程**同时第一次**调用同一 getter 对该指针存在无同步竞态（C11 UB；实践后果限于竞态窗口内偶发一次性小内存泄漏，无脏读/崩溃——GetSerial_ 带 double-check、GetOSFullName 无）；缓存发布后返回**进程级共享只读缓冲，调用方不得释放或写入**；不同 getter 缓存相互独立；Get 数值族与 Set 线程安全（GetDevUdid 出参式、OH_GetOdid thread-local 亦安全） |
| 容量与配额 | 参数名/值各96字节；const参数值4096字节；默认等待超时 DEFAULT_PARAM_WAIT_TIMEOUT 30s、默认设置超时 DEFAULT_PARAM_SET_TIMEOUT 15s（宏在 `interfaces/innerkits/include/param/init_param.h`） |
| 稳定性等级 | 符号清单冻结：Get/Set/Wait/Find等以 `interfaces/innerkits/libbegetutil.versionscript` 与 `interfaces/innerkits/libsystemparam.versionscript` 为界，签名与错误码变更需兼容性评审 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | param服务（init进程内trie共享内存），机制见 [../knowledge/init-Technology.md](../knowledge/init-Technology.md) 系统参数服务一节 |
| 下游影响 | 值变更触发订阅回调与trigger/条件job（[../knowledge/glossary.md](../knowledge/glossary.md) 作业一节） |
| 平级关联 | NAPI systemparameter模块与本组同一底层；CachedParameter为读路径优化 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/syspara/parameter.h` |
| 实现入口 | `interfaces/innerkits/syspara/parameter.c`、`interfaces/innerkits/syspara/param_comm.c` |
| IPC接口码/协议 | 本地socket协议（param服务），消息封装于 `services/param/linux/param_message.c` |
| 测试参考 | `test/unittest/syspara/syspara_unittest.cpp`、`test/unittest/param/param_unittest.cpp`（标准用法范例） |

## 系统参数高频缓存（CachedParameter）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/param/sys_param.h`（libbegetutil） |
| 关键方法 | `CachedParameterCreate(name, defValue)` 创建缓存句柄；`CachedParameterGet(handle)` 读值（头文件内联：commitId未变直接返回缓存值）；`CachedParameterGetChanged(handle, changed)` 读值并报告是否变化；`CachedParameterDestroy(handle)` 销毁 |
| 数据类型 | `CachedHandle`（void*包装）；内部结构 CachedParameter_（workspace指针+commitId+缓存值） |
| 获取方式 | CachedParameterCreate，进程生命周期内持有 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 高频读取场景的免trie查找优化：以commitId（acquire序）判断共享内存是否变更，未变直接返回缓存值 |
| 典型调用流程 | Create一次→每帧/高频处Get→（值变化时内部走cachedParameterCheck刷新）→不再使用时Destroy |
| 前置条件 | 参数workspace已初始化（客户端已初始化） |
| 后置状态 | Destroy释放句柄内存；不修改参数值本身 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 无（读路径） |
| 错误码 | Create失败返回NULL；Get对NULL句柄返回NULL |
| 线程与并发 | 同一句柄跨线程读写需外部同步（内联读未加锁） |
| 容量与配额 | 无 |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | WorkSpace共享内存布局（`interfaces/innerkits/include/param/sys_param.h` 定义 ParamTrieHeader/WorkSpace） |
| 下游影响 | 无 |
| 平级关联 | 与GetParameter等价语义、更快的读路径；高频热点参数（如debug开关）优先选择；JS 面对应跨仓 d.ts `interface/sdk-js/api/@ohos.deviceInfo.d.ts`（工作区路径） |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/param/sys_param.h` |
| 实现入口 | `services/param/base/param_base.c`（CachedParameterCreate/Destroy实现） |
| IPC接口码/协议 | 无（纯进程内共享内存） |
| 测试参考 | `test/unittest/param/atomic_unittest.cpp` |

## 系统参数 C++ 接口（OHOS::system）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/syspara/parameters.h`（模板/异常安全风格，libbegetutil）；`interfaces/innerkits/include/syspara/param_wrapper.h`（C++接口，返回码+出参风格） |
| 关键方法 | `OHOS::system::GetParameter(key, def)` 返回std::string；`GetBoolParameter(key, def)`；模板接口 `GetIntParameter`、`GetUintParameter`（带min/max值域裁剪）；`SetParameter(key, value)` 返回bool；`GetDeviceType()`；param_wrapper.h 风格 `GetStringParameter(key, value, def)`、`GetIntParameter(key, def)`（语义同 syspara C API 组，不重复列举） |
| 数据类型 | std::string接口；模板参数T限定整数类型 |
| 获取方式 | 直接调用（无对象） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | C API的异常安全包装：查不到返回def而非错误码；GetIntParameter对返回值做[min, max]值域保护 |
| 典型调用流程 | C++业务代码直接调用，一次一行；适合配置读取型代码 |
| 前置条件 | 同syspara C API |
| 后置状态 | 同syspara C API |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 同syspara C API（透传） |
| 错误码 | 包装为bool/string返回，原始错误码不透出 |
| 线程与并发 | 同C API（GetDeviceType等返回静态缓冲的接口跨线程不安全） |
| 容量与配额 | 同C API |
| 稳定性等级 | 符号清单冻结（`*GetParameter*`、`*SetParameter*` 通配导出于 `interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | syspara C API |
| 下游影响 | 无 |
| 平级关联 | 模板版（parameters.h）与旧版（param_wrapper.h）并存，新代码优先模板版 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/syspara/parameters.h` |
| 实现入口 | `interfaces/innerkits/syspara/param_wrapper.cpp`、`interfaces/innerkits/syspara/parameter.c`（param_wrapper.h 使用方示例：CJ FFI `interfaces/kits/cj/src_enhance/system_parameter_ffi.cpp`） |
| IPC接口码/协议 | 无（转发C API） |
| 测试参考 | `test/unittest/syspara/syspara_unittest.cpp` |

## 设备信息与版本 getter（进程内）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/syspara/parameter.h`（getter族）、`interfaces/innerkits/include/syspara/sysversion.h`（版本拆解） |
| 关键方法 | 字符串getter：`GetSerial`、`GetOSFullName`、`GetVersionId`、`GetProductModel`、`GetManufacture`、`GetBrand`、`GetMarketName`、`GetProductSeries`、`GetSoftwareModel`、`GetHardwareModel`、`GetHardwareProfile`、`GetAbiList`、`GetDisplayVersion`、`GetIncrementalVersion`、`GetBootloaderVersion`、`GetBuildType`、`GetBuildUser`、`GetBuildHost`、`GetBuildTime`、`GetBuildRootHash`、`GetSecurityPatchTag`、`GetOsReleaseType`、`GetDistributionOS*`（5个）、`GetPerformanceClass`、`GetChipType`、`GetKernelVersionInner`、`GetInstallTime`、`GetDeviceColor`；整数getter：`GetSdkApiVersion`、`GetSdkMinorApiVersion`、`GetSdkPatchApiVersion`、`GetFirstApiVersion`、`GetBootCount`；buffer型：`GetDevUdid(udid, size)`；sysversion.h：`GetMajorVersion`、`GetSeniorVersion`、`GetFeatureVersion`、`GetBuildVersion` |
| 数据类型 | buffer长度约束：UDID_LEN 65、MAX_SERIAL_LEN 65、DISK_SN_LEN 65（宏在 `interfaces/innerkits/syspara/param_comm.h`） |
| 获取方式 | 直接函数调用；const.product.*等由参数区提供 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 读const类参数（构建期/productIni注入），无IPC；未配置返回NULL或def |
| 典型调用流程 | 进程初始化读取一次并缓存到业务对象 |
| 前置条件 | const参数已由param服务加载（cmdline→const→vendor→system加载序） |
| 后置状态 | 无（纯读） |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 无 |
| 错误码 | GetDevUdid失败返回-1；字符串getter失败返回NULL（由调用方判空） |
| 线程与并发 | 返回const char*静态缓冲，getter本身并发调用不安全（C API侧OH_GetOdid注释明确此约束，线程安全版见该组） |
| 容量与配额 | UDID/Serial缓冲65字节 |
| 稳定性等级 | 符号清单冻结（全部getter逐一列于 `interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | const参数区；lite场景走 `interfaces/hals/utils/sys_param/hal_sys_param.c` 产品适配 |
| 下游影响 | 无 |
| 平级关联 | 与C API OH_Get*、SA 3902 AclGet*同源；差异见各组"平级关联" |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/syspara/parameter.h` |
| 实现入口 | `interfaces/innerkits/syspara/sysversion.c` |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/deviceinfo`、`tools/ohos-deviceInfo/src/field_registry.cpp`（注册 11 条字段→getter 映射：7 字符串 + 4 整数，可作字段全景清单参考） |

## 设备信息 ACL 查询（DeviceInfo SA 3902 客户端）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/syspara/parameter.h`（AclGet*声明；libbeget_proxy） |
| 关键方法 | `AclGetSerial()`、`AclGetDevUdid(udid, size)`、`AclGetDiskSN(diskSN, size)`、`AclGetCpuId()`、`AclGetCpuArchitecture()`、`AclGetCpuVendor()`、`AclGetBoardSerial(value, size)`、`AclGetBoardVendor()`、`AclGetBoardProductName()`、`AclGetBiosVendor()`、`AclGetBiosVersion()`、`AclGetBiosReleaseDate()` |
| 数据类型 | 65字节buffer族（UDID_LEN/MAX_SERIAL_LEN/DISK_SN_LEN）；权限拒绝码 BOARD_INFO_PERMISSION_DENIED_CODE 201 |
| 获取方式 | 直接调用；内部经 DeviceInfoKits 单例（`device_info/device_info_kits.h`）按需LoadSystemAbility(3902) |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 进程内取不到时经SA 3902补取（vendor动态注入的标识）；返回值是**最终值**（同步完成，SA不可用降级为进程内读取） |
| 典型调用流程 | 调用AclGet*→进程内参数命中则直返→未命中触发SA 3902加载→IDeviceInfo代理调用→缓存 |
| 前置条件 | samgr可用（SA按需加载）；三方应用侧受应用权限约束（ACCESS_DISK_PHY_INFO等） |
| 后置状态 | SA失败不抛错，返回进程内值或空；成功路径填充缓存 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | OH_GetDiskSN/AclGetDiskSN需 ohos.permission.ACCESS_DISK_PHY_INFO；无权限返回201（BOARD_INFO_PERMISSION_DENIED_CODE，定义于 `interfaces/innerkits/include/syspara/parameter.h`） |
| 错误码 | 201（权限拒绝）；buffer型失败返回-1 |
| 线程与并发 | 字符串getter返回静态缓冲，非线程安全；SA第一次加载有互斥 |
| 容量与配额 | 65字节 |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbeget_proxy.versionscript`）；IDL与SA ID跨仓同步 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | samgr按需加载；SA ID 3902登记于 `device_info/etc/3902.json`（ID常量SYSPARAM_DEVICE_SERVICE_ID在跨仓samgr `system_ability_definition.h`） |
| 下游影响 | 触发deviceinfoservice进程按需拉起（低内存回收策略recycle-strategy） |
| 平级关联 | 与进程内getter同名语义；与C API OH_GetOdid（线程安全thread-local版）互补 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/syspara/parameter.h` |
| 实现入口 | `device_info/device_info.cpp`（AclGet*路由）、`device_info/device_info_kits.cpp`（SA客户端） |
| IPC接口码/协议 | `interfaces/innerkits/IDeviceInfo.idl`（GetUdid（带 TF_IMAGE customMsgOption）/GetSerialID/GetDiskSN/GetCpuId等12方法；env-config 三件套 SetEnvConfig(key, value, userId)/GetEnvConfig(key, value, userId)/RemoveEnvConfig(key, userId)（2026-12-09 核实新增，按 userId 维护 Appenv 配置）；proxy/stub生成物由 `interfaces/innerkits/BUILD.gn` 的 deviceinfo_proxy/deviceinfo_stub 源集承接） |
| 测试参考 | `test/unittest/deviceinfo`；fuzz：`test/fuzztest/aclgetdevudid_fuzzer`、`aclgetserial_fuzzer`、`aclgetdisksn_fuzzer` |

## 服务控制（service_control）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/service_control.h`（libbegetutil） |
| 关键方法 | `ServiceControl(serviceName, action)` 启停服务（action取ServiceAction枚举 START/STOP/RESTART/TERM/START_ONDEMAND/START_PERSISTENT/START_HIGH_PRIORITY）；`ServiceControlWithExtra(serviceName, action, extArgv, extArgc)` 携带扩展参数；`ServiceControlWithExtraByUserId`（SUPPORT_SA_MULTI_USER编译开关）；`ServiceWaitForStatus(serviceName, status, waitTimeout)` 等待服务到达指定状态；`ServiceSetReady(serviceName)` 置READY；`StartServiceByTimer(serviceName, timeout)` 定时启动；`StopServiceTimer(serviceName)` 取消定时 |
| 数据类型 | ServiceStatus枚举（SERVICE_IDLE/STARTING/STARTED/READY/STOPPING/STOPPED/ERROR/SUSPENDED/FREEZED/DISABLED/CRITICAL）；STARTUP_SERVICE_CTL参数名 `startup.service.ctl` |
| 获取方式 | 直接函数调用（底层经param消息通道发控制参数） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 跨进程向init请求启停/状态操作；**返回值是受理结果**（init侧收到并校验通过），不保证服务已完成启动/停止；完成语义用 ServiceWaitForStatus 或 service_watcher 订阅 |
| 典型调用流程 | 封控制消息→socket→param服务识别 `startup.service.ctl` 前缀→转init service manager→fork/kill服务 |
| 前置条件 | 目标服务已在cfg中声明；调用方进程具备对应DAC权限 |
| 后置状态 | init执行状态机迁移并广播服务状态；timer型调用会注册定时任务 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | DAC：`ohos.servicectrl.` = system:servicectrl:0775、`ohos.servicectrl.reboot.` = system:powerctrl:0775（`services/etc/param/ohos.para.dac`）；非system组调用被拒绝 |
| 错误码 | 走PARAM_CODE族（`interfaces/innerkits/include/param/init_param.h`）；init侧最终错误为 INIT_ 枚举（`interfaces/innerkits/include/init_error.h`） |
| 线程与并发 | 可多线程调用（每次独立socket消息）；ServiceWaitForStatus会阻塞调用线程 |
| 容量与配额 | waitTimeout毫秒；timer精度由init事件循环决定 |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbegetutil.versionscript`）；错误码枚举追加不删改 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | param消息通道；init服务管理器（[../knowledge/init-Entity.md](../knowledge/init-Entity.md) 服务一节） |
| 下游影响 | 服务fork/kill、重启策略判定（once/importance/critical，[../knowledge/glossary.md](../knowledge/glossary.md) 保活三字段一节） |
| 平级关联 | begetctl的service控制子命令同源；ServiceWatchForStatus提供完成语义；**无 JS 面**：sdk-js 无服务控制类 d.ts（实测），应用侧不可直接调用——间接通道为 begetctl 命令与 `startup.service.ctl` 参数前缀 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/service_control.h` |
| 实现入口 | `interfaces/innerkits/service_control/service_control.c` |
| IPC接口码/协议 | param消息（前缀参数 `startup.service.ctl`），协议封装 `services/param/linux/param_message.c` |
| 测试参考 | `test/unittest/init/service_by_userid_unittest.cpp`、`test/unittest/begetctl/begetctl_service_control_test.cpp` |

## 服务状态订阅（service_watcher）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/service_watcher.h`（libbeget_proxy） |
| 关键方法 | `ServiceWatchForStatus(serviceName, changeCallback)` 订阅指定服务的状态变化；回调签名 `ServiceStatusChangePtr(key, serviceInfo)` |
| 数据类型 | ServiceInfo{status: ServiceStatus, pid: pid_t}；INVALID_PID 0 |
| 获取方式 | 直接调用；底层复用param watcher通道 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | init在服务状态迁移时（STARTED/READY等）经param写状态参数，watcher链路回调订阅方 |
| 典型调用流程 | 注册回调→init fork/stop服务→写 `startup.service` 状态参数→SA 3901分发→回调在订阅方watch线程触发 |
| 前置条件 | 目标服务已在init注册；订阅方已初始化watch客户端 |
| 后置状态 | 进程退出时订阅自动随连接释放 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 需可读服务状态参数（DAC同param读权限） |
| 错误码 | PARAM_CODE族；重复注册返回 PARAM_WATCHER_CALLBACK_EXIST |
| 线程与并发 | 回调由watch客户端线程派发，回调内禁止长时间阻塞（会饿死同连接的其余通知） |
| 容量与配额 | 同进程订阅数受param watcher上限约束（同KEY重复注册被拒） |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbeget_proxy.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | param_watcher SA 3901分发链（[../knowledge/glossary.md](../knowledge/glossary.md) 参数监听一节） |
| 下游影响 | 无 |
| 平级关联 | 与参数值订阅（WatchParameter）同通道不同KEY空间；ServiceWaitForStatus是轮询/阻塞替代 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/service_watcher.h` |
| 实现入口 | `interfaces/innerkits/service_watcher/service_watcher.c` |
| IPC接口码/协议 | 经SA 3901（IWatcherManager），IDL见 `services/param/watcher/IWatcherManager.idl` |
| 测试参考 | `test/unittest/param/client_unittest.cpp` |

## 参数值订阅（param_watcher SA 3901 客户端）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/syspara/parameter.h`（WatchParameter族）、`interfaces/innerkits/include/param/init_param.h`（SystemWatchParameter）；libbeget_proxy |
| 关键方法 | `WatchParameter(keyPrefix, callback, context)` 按前缀订阅参数值变化；`RemoveParameterWatcher(keyPrefix, callback, context)` 取消订阅；`SystemWatchParameter(keyPrefix, change, context)` 同义（内部服务侧入口，`services/param/watcher/agent/watcher_manager_kits.cpp` 实现）；InImage 变体（2026-12-09 核实新增）：`SystemWatchParameterInImage(keyPrefix, callback, context)`（ParameterChangePtr 签名，`interfaces/innerkits/include/param/init_param.h`）与 `WatchParameterInImage(keyPrefix, callback, context)`（ParameterChgPtr 签名，`interfaces/innerkits/include/syspara/parameter.h`），用于镜像（TF image）场景的参数监听，实现经 watcher 侧 AddWatcherInImage 以 MessageOption::TF_IMAGE 消息标记承载（上游 add-tf-image 特性）；回调签名 ParameterChgPtr/ParameterChangePtr(key, value, context) |
| 数据类型 | keyPrefix非全名时为前缀匹配（"A.B."匹配所有A.B.*参数） |
| 获取方式 | 直接调用；内部WatcherManagerKits单例管理SA连接与死亡重连 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 订阅**值变更事件**；注册成功返回0表示订阅已生效，此后的变更才通知（注册前的历史值不回放） |
| 典型调用流程 | 客户端WatchParameter→agent封装为RemoteWatcher→SA 3901 AddWatcher/RefreshWatcher→param服务写值→OnParameterChange oneway回调→agent分发到注册回调 |
| 前置条件 | keyPrefix合法（字符集/长度）；SA 3901可拉起（param_watcher进程，critical [1,4,240]） |
| 后置状态 | 进程死亡时SA侧清理RemoteWatcher；同key同callback重复注册返回 PARAM_WATCHER_CALLBACK_EXIST |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 订阅受参数读权限约束（DAC+MAC）；三方应用可watch但默认不可set |
| 错误码 | PARAM_CODE族（`interfaces/innerkits/include/param/init_param.h`）：PARAM_CODE_INVALID_PARAM 100、PARAM_CODE_REACHED_MAX 103、PARAM_CODE_TIMEOUT 105、PARAM_CODE_NOT_FOUND 106、PARAM_WATCHER_CALLBACK_EXIST 110、PARAM_WATCHER_GET_SERVICE_FAILED 111、PARAM_CODE_FAIL_CONNECT 114、PARAM_CODE_PERMISSION_DENIED 116；DAC_RESULT_FORBIDED 1001 |
| 线程与并发 | 回调在agent消息线程；回调内不能再同步调用阻塞型param接口 |
| 容量与配额 | 前缀长度≤96；单进程watcher数受agent与SA侧上限约束（具体值待核实：watcher manager侧限额未在头文件标出） |
| 稳定性等级 | 符号清单冻结；IDL变更需两侧同步生成 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | param_watcher SA 3901（`services/param/watcher/sa_profile/param_watcher.json`；ID常量在跨仓samgr）；watch机制见 [../knowledge/init-Technology.md](../knowledge/init-Technology.md) 系统参数服务一节 |
| 下游影响 | SA 3901进程按需拉起（start-mode boot，[../knowledge/glossary.md](../knowledge/glossary.md) 按需启动一节） |
| 平级关联 | NAPI systemparameter watch接口同源；与trigger/条件job（init进程内）区分：trigger只在init内执行，watcher跨进程通知；JS 面对应跨仓 d.ts `interface/sdk-js/api/@ohos.systemParameterEnhance.d.ts`（工作区路径，watch 接口） |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/syspara/parameter.h` |
| 实现入口 | `services/param/watcher/agent/watcher_manager_kits.cpp`、`services/param/watcher/agent/watcher.cpp` |
| IPC接口码/协议 | `services/param/watcher/IWatcherManager.idl`（AddWatcher/DelWatcher/AddRemoteWatcher/DelRemoteWatcher/RefreshWatcher）+ `services/param/watcher/IWatcher.idl`（OnParameterChange oneway回调）；SA侧stub `services/param/watcher/proxy/watcher_manager.cpp` |
| 测试参考 | `test/unittest/param/client_unittest.cpp`；fuzz：`test/fuzztest/addwatcher_fuzzer`、`addremotewatcher_fuzzer` |

## 运行时句柄获取（socket / file / fd_holder）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/init_socket.h`、`interfaces/innerkits/include/init_file.h`、`interfaces/innerkits/include/fd_holder.h`（均libbegetutil） |
| 关键方法 | `GetControlSocket(name)` 按服务名取pre-fork socket fd（环境变量OHOS_SOCKET_前缀）；`GetControlFile(name)` 取cfg下发fd（环境变量OHOS_FILE_前缀）；`ServiceSaveFd(serviceName, fds, fdCount)` 托管本服务fd给init（不关闭原fd）；`ServiceSaveFdWithPoll`（头文件声明但未列入导出清单，非链接可达面，消费方不应依赖）；`ServiceGetFd(serviceName, fdCount)` 取回fd数组（返回int*，调用方负责释放内存） |
| 数据类型 | OHOS_SOCKET_DIR "/dev/unix/socket"；OHOS_SOCKET_ENV_PREFIX "OHOS_SOCKET_"；OHOS_FILE_ENV_PREFIX "OHOS_FILE_"（宏在对应头文件） |
| 获取方式 | 直接调用；fd经环境变量+SCM_RIGHTS传递 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | GetControlSocket/File是**取**（init pre-fork/下发后移交）；SaveFd是**托**（服务退出前托管、重启后取回，实现fd跨重启存活） |
| 典型调用流程 | socket：cfg声明socket→init pre-fork创建→服务进程GetControlSocket拿fd监听；fd_holder：服务停止流程内ServiceSaveFd→服务重启后ServiceGetFd恢复 |
| 前置条件 | socket/file已在服务cfg声明并下发；fd_holder仅支持**本服务自己的fd**（faqs约束） |
| 后置状态 | SaveFd后fd归init代持，服务重启期间不关闭；GetFd取回的是副本fd数组 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | fd按服务身份传递；跨服务托管被拒绝（fd_holder服务校验调用方身份，见 [../knowledge/glossary.md](../knowledge/glossary.md) fd代持一节） |
| 错误码 | 未找到返回-1；ServiceGetFd失败返回NULL |
| 线程与并发 | 服务启动早期（main内）单线程调用为宜 |
| 容量与配额 | 单服务fd数量无头文件级上限（待核实：fd_holder消息容量限制未在头文件标出） |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | init pre-fork socket（[../knowledge/init-Entity.md](../knowledge/init-Entity.md) 服务套接字一节）；fd_holder机制（[../knowledge/init-Technology.md](../knowledge/init-Technology.md) fd代持机制一节） |
| 下游影响 | 托管fd在init进程内存活 |
| 平级关联 | control_fd是反向通道（客户端→init命令），本组是init→服务下发 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/init_socket.h` |
| 实现入口 | `interfaces/innerkits/socket/init_socket.c`、`interfaces/innerkits/file/init_file.c`、`interfaces/innerkits/fd_holder/fd_holder.c` |
| IPC接口码/协议 | 本地socket消息（fd经SCM_RIGHTS） |
| 测试参考 | `test/unittest/init/fd_holder_service_unittest.cpp`、`test/unittest/init/service_socket_unittest.cpp` |

## 设备重启（reboot）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/init_reboot.h`（libbegetutil） |
| 关键方法 | `DoReboot(cmdContent)` 重启，格式 mode:info（updater/shutdown/suspend/charge/flashd等）；`DoRebootExt(mode, option)` 分离参数版 |
| 数据类型 | STARTUP_DEVICE_CTL "startup.device.ctl"；DEVICE_CMD_STOP/SUSPEND/RESUME/FREEZE/RESTORE（宏在头文件） |
| 获取方式 | 直接调用（底层写控制参数） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 请求init执行重启/关机/挂起/进升级模式；返回为受理码，实际重启在init收尾流程异步发生 |
| 典型调用流程 | 写 `startup.device.ctl` 参数→param服务转init→init触发reboot job链（含persist落盘、服务stop）→reboot syscall |
| 前置条件 | 调用方具备reboot DAC权限（powerctrl组） |
| 后置状态 | 不可逆：将走完整重启流程；mode决定reboot reason与目标分区 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | DAC：`ohos.servicectrl.reboot.` = system:powerctrl:0775（`services/etc/param/ohos.para.dac`） |
| 错误码 | 受理失败返回PARAM_CODE族错误；mode非法按默认reboot处理 |
| 线程与并发 | 调用后进程应立即做退出准备 |
| 容量与配额 | 无 |
| 稳定性等级 | 符号清单冻结；mode枚举语义变更属高影响 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | param控制通道；INIT_REBOOT/INIT_REBOOT_PANIC阶段hook（bootstage） |
| 下游影响 | 设备重启、boot mode切换（updater/flashd）；持久化参数强制落盘 |
| 平级关联 | begetctl reboot子命令同源 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/init_reboot.h` |
| 实现入口 | `interfaces/innerkits/reboot/init_reboot_innerkits.c` |
| IPC接口码/协议 | param消息（前缀参数 `startup.device.ctl`） |
| 测试参考 | `test/unittest/init/init_reboot_unittest.cpp`、`test/unittest/begetctl/begetctl_reboot_test.cpp` |

## 事件循环（loopevent）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/loop_event.h`（libbegetutil；实现源集 services/loopevent） |
| 关键方法 | 循环：`LE_GetDefaultLoop`、`LE_CreateLoop`、`LE_RunLoop`（阻塞运行）、`LE_StopLoop`、`LE_CloseLoop`；任务：`LE_CreateStreamServer`/`LE_CreateStreamClient`（TASK_TCP/TASK_PIPE/TASK_SERVER/TASK_CONNECT/TASK_PUBLIC标志）、`LE_CloseTask`、`LE_Send`、`LE_StartAsyncEvent`/`LE_StopAsyncTask`；信号：`LE_CreateSignalTask`、`LE_AddSignal`/`LE_RemoveSignal`；定时：`LE_CreateTimer`、`LE_StartTimer`/`LE_StopTimer`；watch：`LE_StartWatcher`/`LE_RemoveWatcher`（裸fd事件）；idle：`LE_AddIdle`/`LE_DelIdle`/`LE_DelayProc`；buffer：`LE_CreateBuffer`/`LE_FreeBuffer`/`LE_GetBufferInfo`/`LE_GetSendResult` |
| 数据类型 | LoopHandle/TaskHandle/TimerHandle/SignalHandle/WatcherHandle/BufferHandle；EventOper位标志（EVENT_READ/WRITE/ERROR/FREE/TIMEOUT/SIGNAL）；回调族 LE_RecvMessage/LE_SendMessageComplete/LE_ConnectComplete/LE_DisConnectComplete/LE_IncommingConnect |
| 获取方式 | LE_CreateLoop或默认循环单例 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 单线程epoll事件循环（init同款框架对外复用）；所有回调在同一loop线程派发 |
| 典型调用流程 | CreateLoop→创建server/timer/signal任务→LE_RunLoop阻塞→回调处理→LE_StopLoop退出 |
| 前置条件 | 一个进程一个loop线程；不得在回调内阻塞 |
| 后置状态 | LE_CloseTask后任务回调不再触发；LE_CloseLoop释放循环资源 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 无 |
| 错误码 | LE_STATUS（`interfaces/innerkits/include/loop_event.h`）：LE_SUCCESS 0、LE_FAILURE 10000、LE_INVALID_PARAM 10001、LE_NO_MEMORY 10002、LE_DIS_CONNECTED 10003、LE_INVALID_TASK 10004 |
| 线程与并发 | 严格单线程：非loop线程操作任务需经异步任务投递；LOOP_EVENT_USE_EPOLL 1 |
| 容量与配额 | LOOP_MAX_CLIENT 1024、LOOP_MAX_SOCKET 1024、LOOP_DEFAULT_BUFFER 5120、LOOP_MAX_BUFFER 65536、DEFAULT_TIMEOUT 1000 |
| 稳定性等级 | 符号清单冻结（LE_*全列于 `interfaces/innerkits/libbegetutil.versionscript`）；框架语义（单线程）不可破坏 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | epoll/signalfd/timerfd（Linux） |
| 下游影响 | init主循环、param服务、ueventd均基于此框架（[../knowledge/init-Technology.md](../knowledge/init-Technology.md) 事件循环框架一节） |
| 平级关联 | 与三方libevent等价定位；消费方（appspawn等）可直接复用 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/loop_event.h` |
| 实现入口 | `services/loopevent`（loop/signal/socket/timer/idle分文件实现） |
| IPC接口码/协议 | 无（进程内框架） |
| 测试参考 | `test/unittest/loopevent` |

## 钩子管理器（hookmgr）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/hookmgr.h`（libbegetutil；实现在 `interfaces/innerkits/hookmgr/hookmgr.c`） |
| 关键方法 | `HookMgrCreate(name)`→HOOK_MGR*；`HookMgrDestroy`；`HookMgrAdd(hookMgr, stage, prio, hook)`；`HookMgrAddEx(hookMgr, hookInfo)`（带cookie）；`HookMgrDel(hookMgr, stage, hook)`（hook为NULL删整stage）；`HookMgrExecute(hookMgr, stage, executionContext, extraArgs)`；`HookMgrTraversal`；`HookMgrGetHooksCnt`；`HookMgrGetStagesCnt` |
| 数据类型 | HOOK_INFO{stage, prio, hook, hookCookie}；OhosHook签名 `int (*)(const HOOK_INFO*, void*)`；HOOK_EXEC_OPTIONS{flags, preHook, postHook}；执行标志 HOOK_EXEC_REVERSE_ORDER 0x01（按优先级降序）、HOOK_EXEC_EXIT_WHEN_ERROR 0x02 |
| 获取方式 | HookMgrCreate自建或使用默认管理器（传NULL） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 分阶段按优先级执行注册函数；HookMgrExecute返回0表示全部成功（HOOK_EXEC_EXIT_WHEN_ERROR下遇错停止） |
| 典型调用流程 | 宿主模块在既有阶段点HookMgrExecute→扩展方HookMgrAdd注册→init加载时即生效 |
| 前置条件 | hookMgr已创建；stage语义由宿主定义 |
| 后置状态 | 无持久状态 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 无 |
| 错误码 | 返回0成功；ERR_NO_HOOK_STAGE -1000（stage不存在，宏在头文件） |
| 线程与并发 | 使用方自行保证HookMgrAdd与Execute不同线程并发（框架未加锁） |
| 容量与配额 | 无头文件级上限 |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | OH_List（钩子链表存储） |
| 下游影响 | init bootstage体系（见 init 插件引擎组）基于此 |
| 平级关联 | modulemgr管理动态库，hookmgr管理函数级扩展，常配合使用 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/hookmgr.h` |
| 实现入口 | `interfaces/innerkits/hookmgr/hookmgr.c` |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/innerkits/hookmgr_unittest.cpp` |

## 模块管理器（modulemgr）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/modulemgr.h`（libbegetutil；实现在 `interfaces/innerkits/modulemgr/modulemgr.c`） |
| 关键方法 | `ModuleMgrCreate(name)` 管理指定目录的动态模块管理器；`ModuleMgrDestroy`；`ModuleMgrInstall(moduleMgr, moduleName, argc, argv)` 安装（dlopen）；`ModuleMgrUninstall`；`ModuleMgrScan`；`ModuleMgrTraversal`；`ModuleMgrGetCnt`；`ModuleMgrGetArgs`（仅MODULE_CONSTRUCTOR内可用） |
| 数据类型 | `MODULE_CONSTRUCTOR(void)` 宏声明加载期构造函数；`MODULE_DESTRUCTOR(void)` 卸载期析构；MODULE_INSTALL_ARGS{argc, argv} |
| 获取方式 | ModuleMgrCreate |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 管理某目录下动态库（.z.so）的加载/卸载；安装即dlopen并触发MODULE_CONSTRUCTOR |
| 典型调用流程 | ModuleMgrCreate("init")→ModuleMgrInstall(模块名, 参数)→dlopen→CONSTRUCTOR执行注册→ModuleMgrUninstall卸载 |
| 前置条件 | 模块so位于约定路径：/system/lib/模块管理器名/模块名.z.so（见头文件注释） |
| 后置状态 | 卸载执行MODULE_DESTRUCTOR；遍历时可见已装模块 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | so加载路径受进程权限约束 |
| 错误码 | Install失败返回负值/0（dlopen返回值语义）；GetArgs仅在构造期内有效 |
| 线程与并发 | init单线程模型下使用；框架未加锁 |
| 容量与配额 | 无头文件级上限 |
| 稳定性等级 | 符号清单冻结（`interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | dlopen/dlsym |
| 下游影响 | services/modules插件体系、begetctl modulectl命令（[../knowledge/init-Technology.md](../knowledge/init-Technology.md) 插件与钩子机制一节） |
| 平级关联 | 与hookmgr配合：so加载后经CONSTRUCTOR向hookmgr注册 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/modulemgr.h` |
| 实现入口 | `interfaces/innerkits/modulemgr/modulemgr.c` |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/innerkits/modulemgr_unittest.cpp`、`test/unittest/begetctl/begetctl_modulectl_test.cpp` |

## 基础工具（utils / hashmap / list）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/init_utils.h`、`interfaces/innerkits/include/init_hashmap.h`、`interfaces/innerkits/include/list.h`、`interfaces/innerkits/include/beget_ext.h`（StartupLog 宏，导出符号；libbegetutil；实现源集 services/utils） |
| 关键方法 | utils：`DecodeUid`/`DecodeGid`（用户名↔uid/gid，读 `services/etc/passwd`、`services/etc/group`）、`ReadFileToBuf`、`ReadFileData`、`SplitString`、`StringToInt`/`StringToUint`、`MakeDirRecursive`、`WaitForFile(source, maxSecond)`、`WriteAll`、`GetRealPath`、`OpenConsole`、`SetBootCompleted`/`IsBootCompleted`、`IterateNameValuePairs`；hashmap：`OH_HashMapCreate`/`OH_HashMapAdd`/`OH_HashMapFind`/`OH_HashMapGet`/`OH_HashMapRemove`/`OH_HashMapDestory`/`OH_HashMapIsEmpty`/`OH_HashMapTraverse`；list：`OH_ListInit`/`OH_ListAddTail`/`OH_ListAddWithOrder`/`OH_ListFind`/`OH_ListRemove`/`OH_ListRemoveAll`/`OH_ListTraversal`/`OH_ListGetCnt` |
| 数据类型 | HashNode_/HashMapHandle/HashNodeCompare等回调族；ListNode嵌入式节点 |
| 获取方式 | 直接调用（hashmap需Create句柄） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 通用工具容器：与语言运行时无关的最小C基础设施，供本模块与链接libbegetutil的进程复用 |
| 典型调用流程 | DecodeUid解析cfg中uid字段；hashmap做运行期索引表 |
| 前置条件 | DecodeUid要求passwd/group文件已就绪 |
| 后置状态 | OH_HashMapDestory/OH_ListRemoveAll释放节点（可带OnFree回调） |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 无 |
| 错误码 | DecodeUid找不到返回错误值（待核实：当前实现以-1系返回，具体值以 `services/utils` 实现为准） |
| 线程与并发 | 容器未加锁，跨线程需外部同步 |
| 容量与配额 | 无 |
| 稳定性等级 | 符号清单冻结（OH_HashMap*/OH_List*/DecodeUid等列于 `interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | `services/etc/passwd`、`services/etc/group`（uid/gid源数据） |
| 下游影响 | 无 |
| 平级关联 | init_module_engine插件同样使用这些容器；本组符号（OH_HashMap*/OH_List*/DecodeUid/StartupLog）均为 libbegetutil versionscript 导出面成员，属对外 API 而非仅通用实现知识（容器实现机制见 [../knowledge/init-Technology.md](../knowledge/init-Technology.md)） |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/init_utils.h` |
| 实现入口 | `services/utils`（libinit_utils静态库） |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/init/utils_unittest.cpp`、`test/unittest/innerkits/innerkits_unittest.cpp` |

## 系统能力查询（syscap）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/systemcapability.h`（libbegetutil）；C API版头文件在 `interfaces/kits/syscap/include/`（canIUse / OH_IsApiVersionGreaterOrEqual） |
| 关键方法 | `HasSystemCapability(cap)` 查询设备是否支持指定syscap（如SystemCapability.Xxx.Yyy）；`CheckApiVersionGreaterOrEqual(major, minor, patch)` 当前OS版本不低于给定值 |
| 数据类型 | syscap字符串标识 |
| 获取方式 | 直接调用（读参数区构建的syscap集） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 只读查询；编译产物以PCID/SCID比对为基准（工具链见developtools/syscap_codec，跨仓） |
| 典型调用流程 | 业务按能力开关走分支：if (HasSystemCapability(...)) |
| 前置条件 | syscap集已随参数加载 |
| 后置状态 | 无 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 无 |
| 错误码 | bool返回：false表示不支持或参数非法 |
| 线程与并发 | 线程安全（只读） |
| 容量与配额 | 无 |
| 稳定性等级 | 符号清单冻结（HasSystemCapability/CheckApiVersionGreaterOrEqual列于 `interfaces/innerkits/libbegetutil.versionscript`） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | syscap参数集（`interfaces/innerkits/syscap/init_syscap.c` 初始化） |
| 下游影响 | 应用市场分发与C API canIUse同源 |
| 平级关联 | C API组 canIUse 为同一数据的对外面 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/systemcapability.h` |
| 实现入口 | `interfaces/innerkits/syscap/init_syscap.c` |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/syspara/syspara_unittest.cpp` |

## init 插件引擎（libinit_module_engine）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | 聚合头 `interfaces/innerkits/init_module_engine/include/init_module_engine.h`（libinit_module_engine，native stub库：编译期符号校验，运行时符号由init进程实现提供） |
| 关键方法 | 命令扩展：`AddCmdExecutor(cmdName, execCmd)`/`RemoveCmdExecutor`；作业：`DoJobNow(jobName)`；cmdline：`GetParameterFromCmdLine(paramName, value, valueLen)`；参数：`SystemWriteParam`/`SystemReadParam`/`LoadParamsFile(fileName, onlyAdd)`；bootstage钩子（`interfaces/innerkits/init_module_engine/include/bootstage.h`）：`InitAddGlobalInitHook`/`InitAddPreParamServiceHook`/`InitAddPreParamLoadHook`/`InitAddParamLoadFilterHook`/`InitAddPreCfgLoadHook`/`InitAddPostCfgLoadHook`/`InitAddPostPersistParamLoadHook`/`InitAddBootCompleteHook`/`InitAddServiceParseHook`/`InitAddJobParseHook`/`InitAddServiceHook(hook, hookState)`/`InitServiceRestartHook`/`InitAddRebootHook`；`GetBootStageHookMgr` |
| 数据类型 | INIT_BOOTSTAGE枚举（INIT_GLOBAL_INIT 0 ~ INIT_BOOT_COMPLETE 100，完整表在头文件）；上下文结构 SERVICE_PARSE_CTX/JOB_PARSE_CTX/PARAM_LOAD_FILTER_CTX/SERVICE_INFO_CTX/SERVICE_BOOTEVENT_CTX/SERVICE_RESTART_CTX/RebootHookCtx；CmdExecutor签名 |
| 获取方式 | 插件so内直接调用（MODULE_CONSTRUCTOR中注册） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | init扩展点：插件经hook接入既定启动阶段，经AddCmdExecutor扩展cfg命令；stub库保证插件编译期符号正确 |
| 典型调用流程 | 编写插件so→MODULE_CONSTRUCTOR内InitAddPostPersistParamLoadHook/AddCmdExecutor→部署至 /system/lib/init/ 目录→init扫描加载→对应阶段执行 |
| 前置条件 | 符号在stub清单内（`interfaces/innerkits/init_module_engine/stub/libinit.stub.json`）；so位于约定目录 |
| 后置状态 | 命令/hook注册后全局生效直到卸载 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 插件so部署受系统镜像权限管控 |
| 错误码 | AddCmdExecutor返回命令执行器id；hook注册返回0成功 |
| 线程与并发 | 构造期在init单线程内执行；hook体不得阻塞 |
| 容量与配额 | 无 |
| 稳定性等级 | stub符号清单冻结（`interfaces/innerkits/init_module_engine/stub/libinit.stub.json`）；bootstage枚举值不得重排（插件按值注册） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | hookmgr/modulemgr（机制见 [../knowledge/init-Technology.md](../knowledge/init-Technology.md) 插件与钩子机制一节） |
| 下游影响 | `services/modules` 全部插件（bootchart/bootevent/reboot/seccomp/selinux/sysevent/trace/udid/encaps/crashhandler/init_hook/module_update）；其中部分插件代码归属非 init 责任田（依内网责任田归属梳理）：seccomp/encaps→程序访问控制、module_update→升级服务 |
| 平级关联 | begetctl modulectl可运行时装卸插件 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/init_module_engine/include/init_module_engine.h` |
| 实现入口 | `services/init/bootstagehooker.c`（hook体系宿主）；生成物stub由 `interfaces/innerkits/init_module_engine/BUILD.gn` 的 ohos_native_stub_library 产出 |
| IPC接口码/协议 | 无（进程内符号绑定） |
| 测试参考 | `test/unittest/init/cmdexecutor_unittest.cpp`、`test/unittest/modules` |

## 文件系统管理（fs_manager）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | 主头 `interfaces/innerkits/include/fs_manager/fs_manager.h`（libfsmanager_static，`interfaces/innerkits/fs_manager/BUILD.gn`）；子库：`interfaces/innerkits/fs_manager/libfs_dm/include/fs_dm.h`、`interfaces/innerkits/fs_manager/libfs_hvb/include/fs_hvb.h`、`interfaces/innerkits/fs_manager/dm_verity/include/dm_verity.h`、`interfaces/innerkits/fs_manager/switch_root/include/switch_root.h`、`interfaces/innerkits/fs_manager/erofs_overlay/include/dm_merge_overlay.h` 等；责任田归属（依内网责任田归属梳理）：libfs_hvb 与 dm_verity 归 **hisi安全** 责任田（init 仓承载、代码由其维护），libfs_dm 归**启动（init）** 责任田（本仓），fs_manager 主库及 switch_root/erofs_overlay 归本仓 |
| 关键方法 | 主：`LoadFstabFromCommandLine`（从bootargs解析fstab）、`MountAllWithFstabFile(fstabFile, required)`、`FindFstabItemForMountPoint(fstab, mp)`、`DoFormat(devPath, fsType)`、`GetBootSlots`；libfs_dm：`FsDmInitDmDev`、`FsDmCreateDevice`、`FsDmRemoveDevice`、`FsDmCreateLinearDevice`、`LoadDmDeviceTable`、`ActiveDmDevice`；libfs_hvb：`FsHvbInit`、`FsHvbSetupHashtree(fsItem)`、`FsHvbFinal`、`FsHvbGetOps`、`FsHvbGetValueFromCmdLine`、`VerifyExtHvbImage`；dm_verity：`HvbDmVerityinit(fstab)`、`HvbDmVeritySetUp(fsItem)`；switch_root：`SwitchRoot(newRoot)` |
| 数据类型 | Fstab/FstabItem（挂载表条目）；FS_MANAGER_* 挂载标志（CHECK/WAIT/REQUIRED/NOFAIL/HVB/PROJQUOTA/CASEFOLD/COMPRESSION/DEDUP/FORMATTABLE）；MountStatus/SlotStatus/SlotInfo/VabMountInfo/MountResult |
| 获取方式 | 直接调用（init挂载流程与升级子系统复用） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | fstab解析与挂载、device-mapper虚拟块设备管理、hvb校验链、A/B槽位查询；MountAll返回**挂载完成**状态（含required失败的聚合结果） |
| 典型调用流程 | LoadFstabFromCommandLine→逐项FsHvb校验→FsDm建verity设备→mount→required项失败标记挂载失败 |
| 前置条件 | 块设备节点就绪（ueventd）；bootargs含fstab或存在fstab文件 |
| 后置状态 | 挂载成功后分区可访问；REQUIRED项失败进入挂载失败处理（[../knowledge/glossary.md](../knowledge/glossary.md) 必需挂载相关概念见两阶段启动一节） |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 调用方需mount能力（init/升级进程） |
| 错误码 | 返回int：0成功、-1失败族（DoFormat同） |
| 线程与并发 | init单线程挂载流程内使用 |
| 容量与配额 | fstab条目数无头文件级上限 |
| 稳定性等级 | 自由演进（仓内init与升级子系统消费；头文件位于innerkits，结构性变更需评审） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | device-mapper内核接口、hvb校验（[../knowledge/init-Technology.md](../knowledge/init-Technology.md) 两阶段启动与必需分区挂载一节） |
| 下游影响 | 挂载结果决定启动成败；A/B槽位切换被升级子系统使用 |
| 平级关联 | bootargs的ohos.required_mount.*参数与本组解析互为输入 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/fs_manager/fs_manager.h` |
| 实现入口 | `interfaces/innerkits/fs_manager`（libfs_dm/libfs_hvb/dm_verity/switch_root/erofs_overlay各子目录）；主实现在 `services/init/standard/init.c` 挂载流程调用 |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/fs_manager`（libfs_hvb_unittest.cpp、switch_root_unittest.cpp等） |

## seccomp 策略加载（libseccomp）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/seccomp/include/seccomp_policy.h`（seccomp共享库，`interfaces/innerkits/seccomp/BUILD.gn`，仅标准系统） |
| 关键方法 | `SetSeccompPolicyWithName(type, filterName)` 为当前进程加载指定seccomp过滤策略；`IsEnableSeccomp()` 查询系统是否启用 |
| 数据类型 | SeccompFilterType：SYSTEM_SA（系统服务）、SYSTEM_OTHERS（HDF/daemon）、APP（应用）、INDIVIDUAL（独立策略进程）；名字宏 SYSTEM_NAME "system"、APPSPAWN_NAME "appspawn"、NWEBSPAWN_NAME "nwebspawn"、APP_NAME "app" 等 |
| 获取方式 | 直接调用（服务进程启动早期、exec族调用之前） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 加载后进程syscall按策略过滤，违规默认SIGSYS（KILL）或TRAP（按策略文件配置）；**必须在setuid之前设置**（AGENTS与seccomp文档的硬规则） |
| 典型调用流程 | 进程init阶段SetSeccompPolicyWithName(SYSTEM_SA, 服务名)→continue业务；filtername必须与服务名一致（独立策略） |
| 前置条件 | 策略文件 `services/modules/seccomp/seccomp_policy` 已生成对应lib*_filter.z.so |
| 后置状态 | 进程syscall被BPF过滤，不可逆（进程生命周期内） |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 需CAP_SYS_ADMIN类能力（通常init/孵化器调用） |
| 错误码 | bool返回：false=策略不存在或加载失败 |
| 线程与并发 | 启动早期单线程调用 |
| 容量与配额 | 策略文件由 `services/modules/seccomp/scripts/generate_code_from_policy.py` 从 `*.seccomp.policy` 生成（勿手改生成物） |
| 稳定性等级 | 自由演进（appspawn、各服务进程消费；blocklist变更属安全评审项） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | libseccomp/bpf；策略基线 `services/modules/seccomp/seccomp_policy` |
| 下游影响 | 进程syscall边界；加严可致SIGSYS杀进程（[../knowledge/init-Technology.md](../knowledge/init-Technology.md) Seccomp策略机制一节） |
| 平级关联 | appspawn/nwebspawn的spawn侧策略与其进程内APP策略分层；策略文件看护：`services/modules/seccomp/seccomp_policy` 为全部原生服务与应用的 syscall 基线（AGENTS 约束：勿随意修改），变更经该责任田评审并知会受影响服务方；seccomp 插件代码归属**程序访问控制**责任田（责任领域：文件及目录动态访问控制；init 仓承载、代码由该责任田维护——依内网责任田归属梳理） |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/seccomp/include/seccomp_policy.h` |
| 实现入口 | `services/modules/seccomp`（策略加载与生成链） |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/seccomp` |

## 控制通道（control_fd）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/control_fd/control_fd.h`（libcontrolfd静态库，`interfaces/innerkits/control_fd/BUILD.gn`） |
| 关键方法 | `CmdServiceInit(socketPath, func, loop)` init侧启动控制命令服务；`CmdClientInit(socketPath, type, cmd, callback)` 客户端发送命令；`InitPtyInterface(agent, type, cmd, callback)` PTY交互型；`CmdServiceProcessDelClient(pid)`/`CmdServiceProcessDestroyClient` 连接管理 |
| 数据类型 | ActionType：ACTION_SANDBOX/ACTION_DUMP/ACTION_MODULEMGR/ACTION_APP_SPAWNTIME/ACTION_APP_SANDBOX；CmdMessage{msgSize, type, ptyName, cmd}；CallbackControlFdProcess/CallbackSendMsgProcess |
| 获取方式 | init侧CmdServiceInit；客户端CmdClientInit |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | begetctl等CLI与init之间的带PTY控制通道（长命令交互，如sandbox执行）；命令经socket送达后由init在loopevent线程执行 |
| 典型调用流程 | begetctl输入→CmdClientInit发CmdMessage→init CmdService分发→执行结果经PTY回传 |
| 前置条件 | socket路径 `init_control_fd` 已由init创建 |
| 后置状态 | 会话结束销毁CmdTask |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | socket属主/权限由init创建时设定（限shell/系统用户） |
| 错误码 | int返回（LE_STATUS族） |
| 线程与并发 | 服务端回调在init loop线程 |
| 容量与配额 | PTY_BUF_SIZE 4096、PTY_PATH_SIZE 128 |
| 稳定性等级 | 自由演进（libcontrolfd为静态库、仓内与紧耦合模块使用） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | loopevent流任务 |
| 下游影响 | begetctl沙箱命令、appspawn时间统计（[../knowledge/init-Technology.md](../knowledge/init-Technology.md) 调试与控制通道一节） |
| 平级关联 | param控制通道（字符串参数）适合短命令；本通道适合PTY交互 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/control_fd/control_fd.h` |
| 实现入口 | `interfaces/innerkits/control_fd` |
| IPC接口码/协议 | socket路径常量 `init_control_fd`（INIT_CONTROL_FD_SOCKET_PATH宏在头文件） |
| 测试参考 | `test/unittest/init/control_fd_service_unittest.cpp` |

## 设备令牌 HAL（token）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/innerkits/include/token/token.h`（接口声明）、`interfaces/innerkits/token/hal_token.h`（HAL）；实现由产品在 `interfaces/hals/utils/token/hal_token.c` 适配；**非导出面**：上述函数不在任何 versionscript 导出清单（三份清单实测均无），亦不在 bundle.json inner_kits——产品 HAL 适配专用 |
| 关键方法 | `ReadToken(token, len)`、`WriteToken(token, len)`、`GetAcKey(acKey, len)`、`GetProdId(productId, len)`、`GetProdKey(productKey, len)` |
| 数据类型 | token为厂商密文块（长度由产品定义） |
| 获取方式 | 直接调用（走HAL产品实现） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 设备令牌（attest相关）读写经产品HAL落安全存储；Read/Write为产品实现契约 |
| 典型调用流程 | 设备attest流程读token→签名上报 |
| 前置条件 | 产品已提供 `interfaces/hals/utils/token/hal_token.c` 实现 |
| 后置状态 | Write持久化（产品侧保证） |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 令牌属敏感数据；调用方管控由产品/安全框架实施 |
| 错误码 | int返回（产品实现定义；0成功惯例） |
| 线程与并发 | 产品实现约束（待核实：默认实现未声明线程安全） |
| 容量与配额 | 产品定义 |
| 稳定性等级 | 自由演进（HAL契约随产品适配层演进） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | `interfaces/hals/utils/token/hal_token.c`（产品适配） |
| 下游影响 | 设备attest/DRM等安全流程 |
| 平级关联 | `interfaces/hals/utils/sys_param/hal_sys_param.c` 为参数侧同类HAL |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/innerkits/include/token/token.h` |
| 实现入口 | `interfaces/hals/utils/token/hal_token.c`（参考实现位）、`interfaces/innerkits/token/src/token_impl_posix`（posix实现源集） |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/deviceinfo` |

## 启动阶段同步（initsync quickstart）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `initsync/include/init_stage.h`（libinitsync_shared/libinitsync_static，`initsync/BUILD.gn`）；**lite 专有**：以 lite_component 构建（引 build/lite 配置），标准系统不构建 |
| 关键方法 | `InitListen(eventMask, wait)` 监听阶段事件；`SystemInitStage(stage)` 上报阶段完成；`InitStageFinished()` 查询是否完成；`TriggerStage(event, wait, stagelevel)` 触发阶段推进 |
| 数据类型 | QuickstartStage枚举（头文件）；QUICKSTART_IOC_MAGIC 'T'；QUICKSTART_NOTIFY/QUICKSTART_LISTEN/QUICKSTART_STAGE ioctl命令；QUICKSTART_NODE "/dev/quickstart" |
| 获取方式 | 直接调用（ioctl封装） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 芯片/固件侧与用户态间的启动阶段同步（quickstart设备节点ioctl）；等待方阻塞直至指定阶段完成 |
| 典型调用流程 | InitListen(mask, wait)→对端SystemInitStage→ioctl唤醒等待方 |
| 前置条件 | 内核提供quickstart设备节点（依赖芯片内核特性） |
| 后置状态 | 阶段状态持久于驱动侧 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 设备节点权限（依赖内核配置） |
| 错误码 | int返回（ioctl errno语义） |
| 线程与并发 | InitListen可阻塞，需在专用线程或非关键路径调用 |
| 容量与配额 | 无 |
| 稳定性等级 | 自由演进（芯片侧快速启动配套） |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | quickstart内核驱动 |
| 下游影响 | 芯片平台sub-init时序控制 |
| 平级关联 | bootevent（`startup.bootevent` 参数）是用户态侧的启动阶段事件体系 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `initsync/include/init_stage.h` |
| 实现入口 | `initsync/src/init_sync.c` |
| IPC接口码/协议 | ioctl（命令宏在头文件） |
| 测试参考 | 待核实（未发现initsync专属单测目录；以代码审读为准） |

## C API 设备信息与系统能力

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | `interfaces/kits/syscap/include/deviceinfo.h`、同目录 syscap 头文件与 `interfaces/kits/syscap/include/boardinfo.h`（板级信息，构建目标与 innerapi_tags 声明见 `interfaces/kits/syscap/BUILD.gn`） |
| 关键方法 | 设备信息：`OH_GetDeviceType`、`OH_GetManufacture`、`OH_GetBrand`、`OH_GetMarketName`、`OH_GetProductSeries`、`OH_GetProductModel`、`OH_GetProductModelAlias`（@since 14）、`OH_GetSoftwareModel`、`OH_GetHardwareModel`、`OH_GetBootloaderVersion`、`OH_GetAbiList`、`OH_GetSecurityPatchTag`、`OH_GetDisplayVersion`、`OH_GetIncrementalVersion`、`OH_GetOsReleaseType`、`OH_GetOSFullName`、`OH_GetSdkApiVersion`、`OH_GetSdkMinorApiVersion`（@since 19）、`OH_GetSdkPatchApiVersion`（@since 19）、`OH_GetFirstApiVersion`、`OH_GetVersionId`、`OH_GetBuildType`、`OH_GetBuildUser`、`OH_GetBuildHost`、`OH_GetBuildTime`、`OH_GetBuildRootHash`、`OH_GetDistributionOS*`（4个）、`OH_GetDiskSN(diskSn)`（@since 26.1.0）、`OH_GetOdid`（@since 26.1.0，线程安全）；syscap：`canIUse(cap)`、`OH_IsApiVersionGreaterOrEqual(major, minor, patch)`（@since 19）；板级信息（2026-12-09 核实新增）：`OH_BoardInfo_GetCpuId(void)`（@since 26.1.0）、`OH_BoardInfo_GetBoardSn(boardSn)`（@since 26.1.0，需 ohos.permission.ACCESS_BOARD_INFO），头文件 `interfaces/kits/syscap/include/boardinfo.h`，导出约束为该目录符号清单文件（version_script 指向见 `interfaces/kits/syscap/BUILD.gn`） |
| 数据类型 | 全部C函数；syscap SystemCapability.Startup.SystemInfo |
| 获取方式 | 直接调用（链接 `interfaces/kits/syscap` 构建的应用C API动态库） |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 三方/系统应用C API侧设备信息查询；OH_GetOdid返回thread-local存储指针（同线程下次调用前有效，调用方不得free）；其余字符串getter返回静态缓冲（头文件明确非线程安全） |
| 典型调用流程 | C API业务取设备型号/OS版本做适配分支；canIUse做能力判断 |
| 前置条件 | 链接应用C API库；OH_GetDiskSN需权限 |
| 后置状态 | 无 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | OH_GetDiskSN需 ohos.permission.ACCESS_DISK_PHY_INFO，无权限返回201（BOARD_INFO_PERMISSION_DENIED_CODE） |
| 错误码 | 字符串getter失败NULL；整数getter失败0或-1（见头文件各注释）；boardinfo 面：BOARD_INFO_INVALID_PARAM_CODE 401（参数非法）与 BOARD_INFO_PERMISSION_DENIED_CODE 201（权限拒绝），定义于 `interfaces/innerkits/include/syspara/parameter.h` |
| 线程与并发 | OH_GetOdid线程安全；其余getter静态缓冲非线程安全（头文件注释明示） |
| 容量与配额 | 65字节buffer族（diskSn等） |
| 稳定性等级 | API评审冻结：导出符号以 kits/syscap 符号清单文件为界（35个符号，见 `interfaces/kits/syscap/BUILD.gn`）；@since标注随d.ts走 |
 
### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | libbegetutil + libbeget_proxy（内部转发AclGet*） |
| 下游影响 | 无 |
| 平级关联 | 与进程内getter、NAPI deviceinfo模块同源；sdk声明文件（跨仓，工作区路径）：`interface/sdk-js/api/@ohos.deviceInfo.d.ts`、`interface/sdk-js/api/@ohos.boardInfo.d.ts` |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/kits/syscap/include/deviceinfo.h` |
| 实现入口 | `interfaces/kits/syscap/src/deviceinfo.c`、`interfaces/kits/syscap/src/deviceinfo_impl.cpp`、同目录 syscap 实现文件 |
| IPC接口码/协议 | 间接经SA 3902（AclGetDiskSN路径） |
| 测试参考 | `test/unittest/deviceinfo` |

## NAPI / ArkTS / CJ / Taihe kits

### 接口定义

| 子维度 | 内容 |
|---|---|
| 头文件与目标库 | NAPI（`interfaces/kits/jskits/BUILD.gn`）：deviceinfo / systemparameterenhance / boardinfo 与已废弃的 systemparameter 四个so，安装于module目录；CJ FFI（`interfaces/kits/cj`，导出约束 `interfaces/kits/cj/libcj_startup_init_ffi.map` 的Ffi*符号）；Taihe（`interfaces/taihe`：boardInfo/deviceInfo/syscap/systemParameterEnhance四组idl+src）；syscap_ts（`interfaces/kits/syscap_ts`） |
| 关键方法 | systemparameter（已废弃：跨仓 d.ts @ohos.systemparameter.d.ts 标注 deprecated since 9、useinstead @ohos.systemParameterEnhance、systemapi Hide this for inner system use；本仓仍构建 so 供存量兼容，新代码勿用）：get/set/wait/watch参数四原语；deviceinfo：设备信息getter族（JS侧serial/udid/odid/diskSN等，实现调AclGet*）；systemparameterenhance：增强参数接口（src_enhance；跨仓 d.ts 标注 @since 9 dynamic / 23 static、systemapi Hide this for inner system use）；boardinfo：板级信息（cpu/board/bios族，调AclGet*；JS 面跨仓 d.ts @since 26.0.1 dynamic） |
| 数据类型 | napi_value桥接；ArkTS侧接口由跨仓d.ts定义（interface/sdk_c，登记归属） |
| 获取方式 | 应用import对应@ohos模块 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | 应用层systemparameter与deviceInfo能力的NAPI落点；参数watch回调进JS线程 |
| 典型调用流程 | ArkTS调用→napi→libbegetutil/libbeget_proxy→（必要时）SA 3901/3902 |
| 前置条件 | 模块加载（system/lib/module）；deviceinfo依赖bundle_framework可选（DEPENDENT_APPEXECFWK_BASE编译开关） |
| 后置状态 | 无 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | diskSN等板级信息受应用权限管控（201拒绝）；参数写受DAC |
| 错误码 | JS侧异常（错误码-14700101~-14700105族映射） |
| 线程与并发 | 回调在napi注册的JS线程；getter转发进程内静态缓冲语义 |
| 容量与配额 | 同底层C API |
| 稳定性等级 | API评审冻结：d.ts在跨仓interface/sdk_c，本仓实现须与其一致；CJ FFI的Ffi*符号面冻结 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | libbegetutil、libbeget_proxy、bundle_framework（可选） |
| 下游影响 | 应用生态参数与设备信息面 |
| 平级关联 | kits/syscap 的应用C API为C面等价物；taihe/cj为多语言面 |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `interfaces/kits/jskits/src/native_parameters_js.cpp`（参数四原语落点） |
| 实现入口 | `interfaces/kits/jskits/src`、`interfaces/kits/jskits/src_enhance`、`interfaces/kits/cj/src_deviceinfo`、`interfaces/kits/cj/src_enhance`、`interfaces/taihe` |
| IPC接口码/协议 | 经AclGet*/WatchParameter（SA 3901/3902） |
| 测试参考 | `test/unittest/deviceinfo` |

## begetctl CLI

### 接口定义

| 子维度 | 内容 |
|---|---|
| 工具入口 | `services/begetctl/main.c`（可执行文件begetctl；亦支持以子命令名直接链接调用） |
| 子命令表 | 参数类（`services/begetctl/param_cmd.c`）：param ls/get/set/wait/dump/shell/save及短形式 get/set/wait/dump；服务诊断（`services/begetctl/dump_service.c`）：dump_service loop/服务名/all/trigger、dump_appspawn、dump_nwebspawn；插件（`services/begetctl/modulectl.c`）：modulectl list/install/uninstall；重启（`services/begetctl/init_cmd_reboot.c`）：reboot、reboot shutdown/suspend/updater/flashd/charge；日志（`services/begetctl/begetctl_cmd.c`）：set loglevel、get loglevel、dac gid/dac uid；bootchart（`services/begetctl/bootchart_cmd.c`）：bootchart enable/disable/start/stop；计时（`services/begetctl/appspawntime_cmd.c`）：appspawn_time；其余：sandbox（`services/begetctl/sandbox.cpp`）、分区槽（`services/begetctl/partitionslot.cpp`）、misc守护（`services/begetctl/misc_daemon.cpp`）、shell框架（`services/begetctl/shell`） |
| 用法示例 | param set persist.xxx value；param get xxx；param wait xxx [value] [timeout]；dump_service all；modulectl list |
| 获取方式 | /system/bin/begetctl |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | init统一调试入口：参数命令走param客户端；服务/重启命令写控制参数；dump命令经socket/control_fd向init请求快照 |
| 典型调用流程 | begetctl param set …→libbegetutil消息→param服务；begetctl dump_service all→init dump输出 |
| 前置条件 | 目标设备shell权限（paramwatchers/shell组等，见 `services/etc/group`） |
| 后置状态 | 参数/dump副作用与对应库API一致 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | DAC随底层接口（param set受参数DAC；servicectrl受powerctrl/servicectrl组） |
| 错误码 | 终端错误文本+非零退出 |
| 线程与并发 | 单次命令进程 |
| 容量与配额 | 无 |
| 稳定性等级 | 命令名与语义稳定（开发者依赖）；内部实现自由演进 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | libbegetutil、libbeget_proxy、control_fd |
| 下游影响 | 等价触发底层API副作用 |
| 平级关联 | ohos-deviceInfo为设备信息专用CLI |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `services/begetctl/param_cmd.c`（命令表注册行） |
| 实现入口 | `services/begetctl/main.c` 及各命令文件 |
| IPC接口码/协议 | param消息 / control_fd通道 |
| 测试参考 | `test/unittest/begetctl`（begetctl_param_basic_test.cpp等18个用例文件） |

## ohos-deviceInfo CLI

### 接口定义

| 子维度 | 内容 |
|---|---|
| 工具入口 | `tools/ohos-deviceInfo/src/main.cpp`（安装于 /system/bin/cli_tool/executable/ohos-deviceInfo） |
| 子命令表 | get 字段名（查询单字段）；all（全部字段输出）。字段→getter映射 11 条：7 字符串 + 4 整数（`tools/ohos-deviceInfo/src/field_registry.cpp:41-51`） |
| 用法示例 | ohos-deviceInfo get productModel；ohos-deviceInfo all |
| 获取方式 | 直接执行 |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 接口语义 | libbegetutil设备信息getter的CLI封装（封装11个getter：7字符串+4整数，经 field_registry.cpp 注册的 11 条字段映射暴露；工具 README 中 28/8/36 的描述为陈旧数据，以代码为准） |
| 典型调用流程 | 解析子命令→field_registry查getter→调用→OutputSuccess格式化输出 |
| 前置条件 | shell权限 |
| 后置状态 | 无（只读） |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | 随底层getter（板级字段受权限） |
| 错误码 | OutputError错误输出（CLI_ERROR格式） |
| 线程与并发 | 单进程单次执行 |
| 容量与配额 | 无 |
| 稳定性等级 | 工具面稳定；字段集随getter演进 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | libbegetutil |
| 下游影响 | 无 |
| 平级关联 | begetctl无重复字段命令（分工：设备信息专用此工具） |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `tools/ohos-deviceInfo/src/main.cpp` |
| 实现入口 | `tools/ohos-deviceInfo/src/field_registry.cpp`、`tools/ohos-deviceInfo/src/string_getters.cpp`、`tools/ohos-deviceInfo/src/int_getters.cpp` |
| IPC接口码/协议 | 无（进程内库调用） |
| 测试参考 | `tools/ohos-deviceInfo/tests/TEST.md` |

## 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd）

### 接口定义

| 子维度 | 内容 |
|---|---|
| 契约位置与解析方 | 启动cfg（JSON）：`services/etc/init.cfg` 等由init解析（结构jobs/services/import；加载序 /system/etc/init < /vendor/etc/init，分组配置 `services/etc/device.boot.group.cfg`）；参数para：`services/etc/param/ohos.para`、`services/etc/param/ohos_const/ohos.para`、`services/etc/param/ohos.startup.para`；DAC：`services/etc/param/ohos.para.dac`（格式"参数名前缀 属主:属组:权限[:int]"，如 `ohos.servicectrl.` = system:servicectrl:0775）；标签内存：`services/etc/param/ohos.para.size`；服务cfg：`services/param/watcher/etc/param_watcher.cfg`、`device_info/etc/deviceinfoservice.cfg`（字段name/path/critical/uid/gid/start-mode/saspawn/secon/bootevents等）；sa_profile：`services/param/watcher/sa_profile/param_watcher.json`、`device_info/etc/3902.json`（process/systemability数组：name/libpath/run-on-create/distributed/dump_level/recycle-strategy/stop-on-demand）；sandbox：`services/sandbox/system-sandbox.json`、`services/sandbox/chipset-sandbox.json` 及各自64位变体（system-sandbox64.json、chipset-sandbox64.json）、`services/sandbox/appservice-sandbox.json`（sandbox-root/mount-bind-paths/symbol-links）；ueventd：`ueventd/etc/ueventd.config`（device/sysfs/firmware节：节点路径属主权限）；lite 侧（mini/small）使用 `services/etc_lite` 等精简配置（无 trigger/条件 job 与部分服务字段） |
| 声明对象 | 启动作业与服务、参数默认值与权限、SA注册、沙箱目录、设备节点规则 |
| 使用者 | 产品/各子系统配置编写者；解析方为init、param服务、samgr、ueventd |

### 语义与场景

| 子维度 | 内容 |
|---|---|
| 契约语义 | cfg决定init行为编排（job/cmd/service），para提供参数初值，dac定权限基线，sa_profile驱动SA按需拉起，sandbox JSON定义两沙箱挂载拓扑，ueventd.config定设备节点属主 |
| 典型调用流程 | init扫描各目录cfg→合并job/service→执行pre-init/init/post-init→param服务加载para+ dac→按需拉起SA |
| 前置条件 | JSON语法合法（解析失败打印Cfg error并中断启动）；字段名在init支持表内 |
| 后置状态 | 配置生效贯穿本次启动；persist参数落data分区 |

### 规格与约束

| 子维度 | 内容 |
|---|---|
| 权限与授权 | dac文件的权限行本身是授权基线（弱化属安全回归）；sandbox字段决定服务沙箱归属 |
| 错误码 | JSON/字段非法：启动期Cfg error（服务不拉起）；字段超限有各自上限（loadcfg 50KB/20命令、sleep 5s、wait 5s等，见 [../knowledge/coding-standards.md](../knowledge/coding-standards.md)） |
| 线程与并发 | 解析发生在init单线程启动期 |
| 容量与配额 | 参数名/值96字节；参数总数受标签内存规格（ohos.para.size）约束 |
| 稳定性等级 | 向后兼容约束：新旧镜像共存升级场景下不得删除既有字段语义；字段新增按各文档评审 |

### 知识关联

| 子维度 | 内容 |
|---|---|
| 上游依赖 | cJSON解析；概念见 [../knowledge/glossary.md](../knowledge/glossary.md) 启动配置、分组配置、服务、参数DAC各节 |
| 下游影响 | 决定服务拓扑、权限基线、沙箱与设备节点 |
| 平级关联 | 组件化优先级 system < chipset < sys_prod < chip_prod（sub-unit概念见glossary） |

### 代码与符号

| 子维度 | 内容 |
|---|---|
| 接口定义 | `services/etc/init.cfg`（cfg格式样例） |
| 实现入口 | `services/init/init_config.c`（cfg解析）、`services/init/init_group_manager.c`（分组）、`services/param/manager`（para/dac加载） |
| IPC接口码/协议 | 无 |
| 测试参考 | `test/unittest/init/group_unittest.cpp`、`test/unittest/param/dac_unittest.cpp` |
