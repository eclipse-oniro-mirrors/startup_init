# init API清单

本模块全部对外API面的盘点。init 为南向最宽API面模块：共6类API面（A1/A2/A4/A5/A7/A8）、26个API组，横跨三个层次——进程内C/C++库（libbegetutil族）、跨进程SA契约（param_watcher 3901 / deviceinfoservice 3902）、应用侧C API/NAPI。

> 源码基线：`70f661a5fc6c4b5fb5d5b1205758d96f8720ca12`（基线日期：2026-11-23）。
> 每组的契约详情见 [API实体知识](init-Api.md)；本页只回答"有什么、给谁用、多稳定"。

## API分类总览

| API类别 | 覆盖内容（目录/头文件） | 主要消费者 | 稳定性 | 详细条目 |
|---|---|---|---|---|
| Inner API（C innerkits，A1） | `interfaces/innerkits/include`、`interfaces/innerkits` 各实现子目录（libbegetutil / libsystemparam / libbeget_proxy / libcontrolfd / libfsmanager_static / seccomp 等） | 系统服务、框架子系统、芯片SDK | 符号清单冻结（versionscript 管控） | 见"各API面明细"第1节 |
| SA IPC接口（A2） | `interfaces/innerkits/IDeviceInfo.idl`、`services/param/watcher/IWatcherManager.idl`、`services/param/watcher/IWatcher.idl` | 跨进程参数监听方、设备信息查询方 | IDL两侧同步+SA ID跨仓登记 | 见"各API面明细"第2节 |
| C API / CAPI（A4） | `interfaces/kits/syscap/include/deviceinfo.h`、`interfaces/kits/syscap/include/` 下 syscap 头文件、`interfaces/kits/syscap/include/boardinfo.h`（板级信息，2026-12-09 核实新增） | 三方应用/系统应用（C API） | API评审冻结 | 见"各API面明细"第3节 |
| NAPI / ArkTS / CJ / Taihe（A5） | `interfaces/kits/jskits`、`interfaces/kits/cj`、`interfaces/kits/syscap_ts`、`interfaces/taihe` | 应用（ArkTS/Cangjie）、工具链 | API评审冻结（d.ts在跨仓） | 见"各API面明细"第4节 |
| CLI / 工具（A7） | `services/begetctl`、`tools/ohos-deviceInfo` | 开发者/调试 | 命令语义稳定 | 见"各API面明细"第5节 |
| 配置声明格式（A8） | `services/etc`、`services/etc/param`、`services/sandbox`、`ueventd/etc`、sa_profile JSON | 配置编写者/各产品/驱动 | 向后兼容约束 | 见"各API面明细"第6节 |

说明：init 无 HDI（A3）与 DDK（A6）类别API面，已裁剪。

## 各API面明细

### 1. Inner API（C/C++ innerkits）

| 头文件 | 库（BUILD.gn目标） | 接口组/类 | 用途一句话 | 条目 |
|---|---|---|---|---|
| `interfaces/innerkits/include/syspara/parameter.h` | libbegetutil / libsystemparam | GetParameter / SetParameter / WaitParameter 族 | 系统参数读写与等待 | 系统参数读写与等待（syspara C API） |
| `interfaces/innerkits/include/param/sys_param.h` | libbegetutil | CachedParameter 族 | 高频读取参数的免IPC缓存 | 系统参数高频缓存（CachedParameter） |
| `interfaces/innerkits/include/syspara/parameters.h`、`interfaces/innerkits/include/syspara/param_wrapper.h` | libbegetutil | OHOS::system C++接口 | 模板/异常安全与返回码+出参两种 C++ 接口风格 | 系统参数 C++ 接口（OHOS::system） |
| `interfaces/innerkits/include/syspara/sysversion.h` | libbegetutil | GetMajorVersion 族 | 版本号拆解查询 | 设备信息与版本 getter（进程内） |
| `interfaces/innerkits/include/syspara/parameter.h`（AclGet* 声明） | libbeget_proxy | AclGetDevUdid / AclGetSerial / AclGetBoard* 等 | 经SA 3902的设备标识查询 | 设备信息 ACL 查询（DeviceInfo SA 3902 客户端） |
| `interfaces/innerkits/include/service_control.h` | libbegetutil | ServiceControl 族 | 跨进程启停/查询系统服务（无 JS 面） | 服务控制（service_control） |
| `interfaces/innerkits/include/service_watcher.h` | libbeget_proxy | ServiceWatchForStatus | 订阅服务状态变化 | 服务状态订阅（service_watcher） |
| `interfaces/innerkits/include/syspara/parameter.h`（Watch 族）、`interfaces/innerkits/include/param/init_param.h` | libbeget_proxy | WatchParameter / SystemWatchParameter / RemoveParameterWatcher | 订阅参数值变化（SA 3901） | 参数值订阅（param_watcher SA 3901 客户端） |
| `interfaces/innerkits/include/init_socket.h`、`interfaces/innerkits/include/init_file.h`、`interfaces/innerkits/include/fd_holder.h` | libbegetutil | GetControlSocket / GetControlFile / ServiceSaveFd 族 | 取 pre-fork socket、cfg下发fd、fd代持 | 运行时句柄获取（socket / file / fd_holder） |
| `interfaces/innerkits/include/init_reboot.h` | libbegetutil | DoReboot / DoRebootExt | 重启/挂起/进升级模式 | 设备重启（reboot） |
| `interfaces/innerkits/include/loop_event.h` | libbegetutil | LE_* 单线程事件循环 | init同款事件循环框架复用 | 事件循环（loopevent） |
| `interfaces/innerkits/include/hookmgr.h` | libbegetutil | HookMgr* | 分阶段钩子注册与执行 | 钩子管理器（hookmgr） |
| `interfaces/innerkits/include/modulemgr.h` | libbegetutil | ModuleMgr* + MODULE_CONSTRUCTOR | 动态插件加载管理 | 模块管理器（modulemgr） |
| `interfaces/innerkits/include/init_utils.h`、`interfaces/innerkits/include/init_hashmap.h`、`interfaces/innerkits/include/list.h`、`interfaces/innerkits/include/beget_ext.h` | libbegetutil | DecodeUid / OH_HashMap* / OH_List* | 通用工具与容器 | 基础工具（utils / hashmap / list） |
| `interfaces/innerkits/include/systemcapability.h` | libbegetutil | HasSystemCapability / CheckApiVersionGreaterOrEqual | syscap查询 | 系统能力查询（syscap） |
| `interfaces/innerkits/init_module_engine/include/init_module_engine.h`（聚合头） | libinit_module_engine（native stub） | InitAddGlobalInitHook / AddCmdExecutor 族 | init插件接入启动阶段 | init 插件引擎（libinit_module_engine） |
| `interfaces/innerkits/include/fs_manager/fs_manager.h`（主）、`interfaces/innerkits/fs_manager/libfs_dm/include/fs_dm.h` 等 | libfsmanager_static / libfs_dm / libfs_hvb / dm_verity / switch_root / erofs_overlay | MountAllWithFstabFile / FsDm* / FsHvb* | 挂载与虚拟块设备管理 | 文件系统管理（fs_manager） |
| `interfaces/innerkits/seccomp/include/seccomp_policy.h` | seccomp | SetSeccompPolicyWithName / IsEnableSeccomp | 进程加载seccomp策略 | seccomp 策略加载（libseccomp） |
| `interfaces/innerkits/control_fd/control_fd.h` | libcontrolfd（静态库） | CmdServiceInit / CmdClientInit | init控制通道（begetctl/appspawn侧） | 控制通道（control_fd） |
| `interfaces/innerkits/token/hal_token.h`、`interfaces/innerkits/include/token/token.h` | libtoken_hal 产品适配 | ReadToken / WriteToken / GetAcKey | 设备令牌读写HAL（非导出面：无 versionscript 符号，产品适配专用） | 设备令牌 HAL（token） |
| `initsync/include/init_stage.h` | initsync 源集 | InitListen / SystemInitStage | quickstart ioctl 启动阶段同步（lite 专有：lite_component 构建） | 启动阶段同步（initsync quickstart） |

### 2. SA IPC接口（IDL）

| IDL文件 | SA | SA ID | 服务端实现 | 客户端形态 | 条目 |
|---|---|---|---|---|---|
| `services/param/watcher/IWatcherManager.idl`（配 `services/param/watcher/IWatcher.idl` 回调） | param_watcher | 3901（登记于 `services/param/watcher/sa_profile/param_watcher.json`） | `services/param/watcher/proxy/watcher_manager.cpp`（生成stub分发） | WatcherManagerKits（`services/param/watcher/agent/watcher_manager_kits.cpp`），编入 libbeget_proxy | 参数值订阅（param_watcher SA 3901 客户端） |
| `interfaces/innerkits/IDeviceInfo.idl` | deviceinfoservice | 3902（登记于 `device_info/etc/3902.json`） | `device_info/device_info_service.cpp`（生成stub分发） | DeviceInfoKits（`device_info/device_info_kits.cpp`），编入 libbeget_proxy | 设备信息 ACL 查询（DeviceInfo SA 3902 客户端） |

SA ID 常量 PARAM_WATCHER_DISTRIBUTED_SERVICE_ID / SYSPARAM_DEVICE_SERVICE_ID 定义于跨仓 samgr `system_ability_definition.h`，本仓以 sa_profile JSON + 常量引用登记。

### 3. C API / CAPI

| d.ts / 头文件 | Kit归属 | syscap | 开放级别 | 条目 |
|---|---|---|---|---|
| `interfaces/kits/syscap/include/deviceinfo.h`（应用C API库，导出符号以 kits/syscap 符号清单文件（由 `interfaces/kits/syscap/BUILD.gn` 指向）为界） | Basic Services Kit（d.ts在跨仓 interface/sdk_c，登记归属） | SystemCapability.Startup.SystemInfo | 公共API | C API 设备信息与系统能力 |
| `interfaces/kits/syscap/include/` 下 syscap 头文件（canIUse / OH_IsApiVersionGreaterOrEqual） | 同上 | 同上 | 公共API | C API 设备信息与系统能力 |
| `interfaces/kits/syscap/include/boardinfo.h`（OH_BoardInfo_GetCpuId / OH_BoardInfo_GetBoardSn，导出约束见 `interfaces/kits/syscap/BUILD.gn` 的符号清单指向） | Basic Services Kit（d.ts在跨仓，登记归属） | SystemCapability.Startup.SystemInfo | 公共API | C API 设备信息与系统能力 |

### 4. NAPI / ArkTS / CJ / Taihe

| 产物（BUILD.gn目标） | 源码位置 | 对应语言面 | 条目 |
|---|---|---|---|
| deviceinfo / systemparameterenhance / boardinfo（napi so，安装至 module 目录；systemparameter 已废弃，见对应条目标注） | `interfaces/kits/jskits/src`、`interfaces/kits/jskits/src_enhance` | ArkTS（d.ts在跨仓） | NAPI / ArkTS / CJ / Taihe kits |
| CJ FFI（libcj_startup_init_ffi.map 约束导出 Ffi* 符号） | `interfaces/kits/cj/src_deviceinfo`、`interfaces/kits/cj/src_enhance` | Cangjie | NAPI / ArkTS / CJ / Taihe kits |
| syscap_ts | `interfaces/kits/syscap_ts` | ArkTS syscap | NAPI / ArkTS / CJ / Taihe kits |
| boardInfo / deviceInfo / syscap / systemParameterEnhance（taihe idl） | `interfaces/taihe` | Taihe框架 | NAPI / ArkTS / CJ / Taihe kits |

### 5. CLI / 工具

| 工具 | 入口 | 子命令/用法 | 说明 | 条目 |
|---|---|---|---|---|
| begetctl | `services/begetctl/main.c` | param get/set/wait/dump/ls/shell/save、dump_service、modulectl、reboot、bootchart、set/get loglevel、dac、appspawn_time 等 | init统一调试CLI（命令表见条目） | begetctl CLI |
| ohos-deviceInfo | `tools/ohos-deviceInfo/src/main.cpp` | get 字段名 / all | 设备信息查询CLI（field_registry.cpp 注册 11 条字段映射：7 字符串 + 4 整数） | ohos-deviceInfo CLI |

### 6. 配置声明格式

| 格式 | 典型文件位置 | 声明对象 | 解析方 | 条目 |
|---|---|---|---|---|
| 启动cfg（JSON：jobs/services/import） | `services/etc/init.cfg`、`services/etc/device.boot.group.cfg` | 启动作业、系统服务、导入关系 | init（本仓） | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |
| 系统参数 .para / .para.dac / .para.size | `services/etc/param/ohos.para`、`services/etc/param/ohos.para.dac` | 参数默认值、DAC、标签内存规格 | param服务（本仓） | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |
| 服务cfg（含uid/gid/caps/secon/start-mode/ondemand/bootevents字段） | `services/param/watcher/etc/param_watcher.cfg`、`device_info/etc/deviceinfoservice.cfg` | 单个SA进程的service声明 | init（本仓） | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |
| sa_profile JSON（systemability数组） | `services/param/watcher/sa_profile/param_watcher.json`、`device_info/etc/3902.json` | SA注册（ID/so路径/回收策略） | samgr+init | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |
| sandbox JSON（sandbox-root/mount-bind-paths/symbol-links） | `services/sandbox/system-sandbox.json`、`services/sandbox/chipset-sandbox.json` 及各自64位变体（system-sandbox64.json、chipset-sandbox64.json）、`services/sandbox/appservice-sandbox.json` | 系统/芯片沙箱目录结构 | init沙箱（本仓） | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |
| ueventd.config（device/sysfs/firmware节） | `ueventd/etc/ueventd.config` | 设备节点权限与属主 | ueventd（本仓） | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |
| fstab（挂载表） | 由bootargs/fstab.required提供 | 必需分区挂载 | fs_manager（本仓） | 启动配置与参数声明格式（cfg / para / dac / sa_profile / sandbox / ueventd） |

## 消费者视图

| API面 | 已知主要消费方 | 跨仓同步点（如有） |
|---|---|---|
| libbegetutil / libsystemparam（参数、服务控制、utils） | 几乎全部系统子系统（电源、窗口、包管理等均读参数）；innerapi_tags 含 chipsetsdk_sp / platformsdk | versionscript 符号清单（`interfaces/innerkits/libbegetutil.versionscript` 等） |
| libbeget_proxy（watch / AclGet* / ServiceWatchForStatus） | 需要订阅参数或查询设备标识的系统服务与应用框架 | SA ID（samgr `system_ability_definition.h`）、IDL生成物 |
| kits/syscap 应用C API库 | 三方/系统应用（C API场景） | d.ts与sdk_c跨仓；符号清单文件由 `interfaces/kits/syscap/BUILD.gn` 指向 |
| jskits / cj / taihe kits | 应用与工具链 | d.ts/接口定义在跨仓 interface/sdk_c（登记归属，不展开） |
| init_module_engine | `services/modules` 全部插件仓内模块、部分产品插件 | stub符号清单 `interfaces/innerkits/init_module_engine/stub/libinit.stub.json` |
| seccomp / fs_manager / initsync | appspawn（spawn侧seccomp）、升级子系统（fs_dm/hvb）、芯片侧快速启动 | 策略文件由 `services/modules/seccomp` 生成 |
| cfg / para / sa_profile / sandbox JSON | 各产品（vendor/sys_prod/chip_prod目录）、驱动（ueventd.config） | 加载顺序契约：system < chipset < sys_prod < chip_prod |

## 稳定性与变更边界

- **自由演进**：control_fd、token、initsync、基础utils/hashmap/list等纯仓内协作面；fs_manager子库、seccomp加载面随本仓演进（有芯片SDK间接消费，结构性变更需评估）。
- **符号清单冻结（versionscript管控）**：libbegetutil / libsystemparam / libbeget_proxy / kits/syscap 应用C API库的全部导出符号以对应 versionscript/map 文件为边界，增删改导出符号须兼容性评审（AGENTS.md明确不得随意变更签名与错误码枚举）。
- **需跨仓同步**：SA ID 3901/3902（samgr `system_ability_definition.h`）；IDL接口变更需两侧proxy/stub同步再生成；C API/NAPI d.ts在跨仓 interface/sdk_c。
- **向后兼容约束（A8）**：cfg/para/sandbox JSON为新旧镜像共存的启动契约，删改字段需兼容旧镜像升级场景；参数DAC弱化属安全回归。
