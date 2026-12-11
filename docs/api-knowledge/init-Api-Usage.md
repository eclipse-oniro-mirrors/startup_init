# init API场景用法

面向SDD需求开发的场景知识：**需求场景 → API组合 → 用法骨架 → 约束检查点**。每节回答"要做X需求，用哪些API、怎么组合、坑在哪"。场景选取标准：SDD需求开发中反复出现的调用模式（消费方接入、能力扩展、状态订阅、配置变更等）。

> 源码基线：`70f661a5fc6c4b5fb5d5b1205758d96f8720ca12`（基线日期：2026-11-23）。
> 单API契约见 [API实体知识](init-Api.md)；新增API规范见 [api-conventions.md](api-conventions.md)。

## 场景：系统服务读取配置类参数（含高频缓存路径）

| 子维度 | 内容 |
|---|---|
| 需求描述 | 新系统服务启动时从系统参数读取自身配置（特性开关、级别等）；高频读取需缓存。SDD设计先确定三件事：调用方身份（系统服务/三方应用）、是否需要写权限、读频次（一次 vs 每帧） |
| 涉及API | [API实体知识](init-Api.md) 系统参数读写与等待（syspara C API）→ GetParameter / GetIntParameter / SetParameter；高频路径→ 系统参数高频缓存（CachedParameterCreate/Get/Destroy）；JS 应用侧对应 @ohos.systemParameterEnhance（跨仓 d.ts） |
| 用法骨架 | 一次读取：GetParameter查值带def；高频读取：Create→每帧Get→Destroy；设置：SetParameter后可WaitParameter确认 |
| 约束检查点 | 键96字节小写数字下划线点；值96字节；三方应用默认只读；写需DAC放行（`services/etc/param/ohos.para.dac`）；读失败返回def不是错误；CachedParameter同句柄跨线程需外部同步 |
| 常见错误 | 把"返回def"当成功值→根因：查不到不报错→正确做法：对关键参数先用WaitParameter等init期赋值；高频场景每次GetParameter→根因：trie查找开销→正确做法：CachedParameter |

```cpp
// 一次读取（C++）
int debug = OHOS::system::GetIntParameter("persist.my_svc.debug", 0);

// 高频读取
CachedHandle h = CachedParameterCreate("persist.my_svc.level", "0");
const char *level = CachedParameterGet(h); // commitId未变直接命中缓存
// ... 每帧重复Get ...
CachedParameterDestroy(h);

// 设置并等待生效（服务端写后，另一进程确认）
SetParameter("persist.my_svc.enabled", "true");
WaitParameter("persist.my_svc.enabled", "true", 30); // 超时返回负值
```

## 场景：作为系统服务订阅参数变化（SA 3901 接入）

| 子维度 | 内容 |
|---|---|
| 需求描述 | 服务需要在某类参数值变化时刷新行为（如低内存开关、调试级别）。SDD设计先确定：订阅前缀粒度（全名 vs 前缀）、回调线程可否阻塞、注册/反注册生命周期 |
| 涉及API | [API实体知识](init-Api.md) 参数值订阅（param_watcher SA 3901 客户端）→ WatchParameter / RemoveParameterWatcher；底层SA见 IWatcherManager.idl |
| 用法骨架 | 注册回调（前缀可family匹配）→回调内轻处理/投递→进程清理时Remove |
| 约束检查点 | 前缀≤96字节；注册成功只覆盖**此后**的变更（先Watch再改值的时序）；回调在agent消息线程，禁止阻塞；同key同callback重复注册返回 PARAM_WATCHER_CALLBACK_EXIST；三方应用仅只读前缀 |
| 常见错误 | 注册前改参数期望收到通知→根因：无历史回放→正确做法：先Watch再读当前值再等变更；回调里做同步重活→根因：饿死同连接通知→正确做法：投递到业务线程 |

```cpp
static void OnParamChange(const char *key, const char *value, void *context)
{
    // 轻处理或投递；禁止阻塞调用
}
WatchParameter("persist.my_svc.", OnParamChange, nullptr); // 前缀订阅
RemoveParameterWatcher("persist.my_svc.", OnParamChange, nullptr);
```

## 场景：进程内启停其余系统服务并等待就绪

| 子维度 | 内容 |
|---|---|
| 需求描述 | 模块需要在运行时拉起/停止某系统服务（如触发采集进程）。SDD设计先确定：调用方DAC组（servicectrl）、需要受理还是完成语义、超时预算 |
| 涉及API | [API实体知识](init-Api.md) 服务控制（service_control）→ ServiceControl / ServiceControlWithExtra / ServiceWaitForStatus / StartServiceByTimer；完成通知→ 服务状态订阅（ServiceWatchForStatus） |
| 用法骨架 | 受理：ServiceControl(name, STOP)；完成：ServiceWaitForStatus(name, SERVICE_STOPPED, timeout) 或 WatchForStatus回调；定时：StartServiceByTimer/StopServiceTimer |
| 约束检查点 | 调用方须在servicectrl/对应DAC组（`services/etc/param/ohos.para.dac`）；ServiceControl返回仅是受理；目标服务须已在cfg声明；WaitForStatus阻塞调用线程；action用ServiceAction枚举勿裸数字 |
| 常见错误 | 以ServiceControl返回0判定"已启动"→根因：受理≠完成→正确做法：WaitForStatus(SERVICE_READY/STARTED)或订阅；停止后立即释放资源→根因：STOPPING中状态→正确做法：等STOPPED |

```cpp
ServiceControl("my_collector", START); // 受理
int ret = ServiceWaitForStatus("my_collector", SERVICE_READY, 3000); // 完成语义
if (ret != 0) { /* 超时/失败处理 */ }
// 定时场景
StartServiceByTimer("my_collector", 60000);
StopServiceTimer("my_collector");
```

## 场景：服务接入 pre-fork socket 与 fd 代持

| 子维度 | 内容 |
|---|---|
| 需求描述 | 新服务需要socket先于进程就绪（避免竞态窗），或崩溃重启后fd不失效。SDD设计先确定：socket声明字段（cfg）、fd归属边界（本服务）、重启恢复时序 |
| 涉及API | [API实体知识](init-Api.md) 运行时句柄获取（socket / file / fd_holder）→ GetControlSocket / GetControlFile / ServiceSaveFd / ServiceGetFd；cfg声明格式见 启动配置与参数声明格式一节 |
| 用法骨架 | cfg声明socket→服务main内GetControlSocket拿fd→listen；退出前ServiceSaveFd(自己的fd)→重启后ServiceGetFd恢复 |
| 约束检查点 | GetControlSocket按cfg中socket的name匹配（环境变量OHOS_SOCKET_）；**fd_holder只支持本服务自己的fd**（跨服务托管被拒，faqs约束）；ServiceGetFd返回数组内存需调用方free；SaveFd不转移关闭责任 |
| 常见错误 | 服务A托管服务B的fd→根因：身份校验拒绝→正确做法：各服务只托管自身fd；GetFd后不释放内存→泄漏；忘记cfg声明socket→GetControlSocket返回-1 |

```cpp
// main早期：取pre-fork socket
int fd = GetControlSocket("my_service_socket"); // -1表示未下发
// 退出路径（配合on-stop job）：托管fd供重启恢复
int fds[] = { listenFd, dataFd };
ServiceSaveFd("my_service", fds, 2);
// 重启后恢复
size_t cnt = 0;
int *fds = ServiceGetFd("my_service", &cnt);
if (fds != nullptr) { /* 恢复使用 */ free(fds); }
```

## 场景：作为 init 插件扩展启动阶段能力

| 子维度 | 内容 |
|---|---|
| 需求描述 | 需要在init既定阶段插入逻辑（如参数加载后校正、cfg解析扩展字段、新增cfg命令）。SDD设计先确定：目标bootstage阶段、hook优先级、是否需要新命令、部署形态（动态so） |
| 涉及API | [API实体知识](init-Api.md) init 插件引擎（libinit_module_engine）→ MODULE_CONSTRUCTOR + InitAddPostPersistParamLoadHook / InitAddServiceParseHook / AddCmdExecutor；底层 钩子管理器（hookmgr）/ 模块管理器（modulemgr） |
| 用法骨架 | 插件so内MODULE_CONSTRUCTOR注册hook/命令→构建部署至 /system/lib/init/ →init加载执行；命令在cfg中以新cmdName调用 |
| 约束检查点 | 符号必须在 `interfaces/innerkits/init_module_engine/stub/libinit.stub.json` 清单内（编译期校验）；阶段值取INIT_BOOTSTAGE枚举不硬编码数字；hook体内禁止阻塞（init单线程）；加载/持久化参数用SystemWriteParam/LoadParamsFile而非自开管道 |
| 常见错误 | hook里同步等外部进程→冻结init主循环→正确做法：loopevent异步任务；hook外普通函数调AddCmdExecutor→注册时序错→正确做法：统一在MODULE_CONSTRUCTOR内 |

```cpp
// 插件so源码骨架（参考 services/modules/bootchart/bootchart.c 用法）
MODULE_CONSTRUCTOR(void)
{
    InitAddPostPersistParamLoadHook(0, MyParamPostLoad);   // 阶段hook
    AddCmdExecutor("mycmd", ExecuteMyCmd);                 // 扩展cfg命令
}
static int MyParamPostLoad(const HOOK_INFO *info, void *ctx)
{
    SystemWriteParam("persist.my_plugin.ready", "1");
    return 0; // 0成功；非0在EXIT_WHEN_ERROR模式下中断后续hook
}
```

## 场景：系统服务进程启用 seccomp 策略

| 子维度 | 内容 |
|---|---|
| 需求描述 | 新系统服务需收敛syscall攻击面，接入系统seccomp基线或独立策略。SDD设计先确定：进程类别（SYSTEM_SA/SYSTEM_OTHERS/APP/INDIVIDUAL）、策略名（独立策略必须与服务名一致）、设置时机（setuid前） |
| 涉及API | [API实体知识](init-Api.md) seccomp 策略加载（libseccomp）→ SetSeccompPolicyWithName / IsEnableSeccomp；策略文件 `services/modules/seccomp/seccomp_policy` |
| 用法骨架 | 进程初始化早期（SetPerms流程中、setuid之前）调用SetSeccompPolicyWithName→确认返回true→继续业务 |
| 约束检查点 | **必须在setuid前设置**（顺序错误=安全回归，见 [../knowledge/coding-standards.md](../knowledge/coding-standards.md)）；INDIVIDUAL型filtername==服务名；策略文件变更需经安全评审（blocklist加严可致SIGSYS杀进程）；勿手改生成的lib*_filter.z.so；策略文件为全部原生服务的 syscall 基线（变更经对应责任田评审并知会受影响服务方）；seccomp 插件归**程序访问控制**责任田看护（init 仓承载，依内网责任田归属梳理） |
| 常见错误 | exec后再设置→根因：子进程已换栈→正确做法：孵化器/进程main早期；策略名与进程名不一致→加载失败返回false |

```cpp
if (IsEnableSeccomp()) {
    bool ok = SetSeccompPolicyWithName(SYSTEM_SA, "my_service"); // 独立策略名==服务名
    if (!ok) { /* 策略缺失，按安全基线决策：fail-fast或放行告警 */ }
}
```

## 场景：使用 begetctl 与 ohos-deviceInfo 排查启动问题

| 子维度 | 内容 |
|---|---|
| 需求描述 | 开发/测试期定位参数未生效、服务未拉起、启动耗时问题。SDD设计先确定：需要的状态面（参数值/服务状态/触发器/插件）与设备shell权限 |
| 涉及API | [API实体知识](init-Api.md) begetctl CLI → param get/set/wait/dump、dump_service all/trigger、modulectl list、set loglevel；ohos-deviceInfo CLI → get/all |
| 用法骨架 | param dump看参数区→param get定位键值→dump_service trigger看job触发链→set loglevel调init日志级别→modulectl list确认插件加载 |
| 约束检查点 | param set persist.*会持久化（重启保留，测试后清理）；reboot/updater类命令影响真机（AGENTS红线：非明确要求不执行）；dac组要求见 `services/etc/group` |
| 常见错误 | 用begetctl改persist参数后不复位→污染后续测试；dump_service在非root shell下部分字段缺省→权限所致非缺陷 |

```bash
# 参数与触发链排查
begetctl param get persist.my_svc.level
begetctl param dump           # 参数区全景
begetctl dump_service all     # 服务状态快照
begetctl dump_service trigger # trigger/job执行链
begetctl set loglevel 3       # init日志级别
begetctl modulectl list       # 已加载插件
# 设备信息核对
ohos-deviceInfo all
```
