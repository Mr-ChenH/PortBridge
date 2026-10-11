# 后端接口第三阶段实施与验证

> **完成状态复核：受限实现已交付，原计划未完全完成。** 新增审核复现了 provider 切换时 refresh token 跨来源发送、multipart 遮蔽、合并策略显示/提交不一致、Swagger CSV、multipleOf 等问题，共 11 项问题或策略缺口。详细触发条件、证据、能力边界和修复要求见 [第三阶段完成状态复核](backend-api-phase3-completion-audit.md)。这 11 项随后由独立审核修复构建更正，见 [审核修复报告](backend-api-phase3-audit-fix.md)；旧包与当时证据保留。下文保留当时的实施与验证记录；历史测试和打包通过不代表这些新增问题已修复。

本轮将第三阶段后半部分接入原生应用：外部文件/URL异步获取、OAuth浏览器回调/交换/刷新、multipart文件选择与媒体类型、自动检查/通知/退避，以及更细粒度的合并策略。

## 实现

- `BackendApiExternalRefs` 使用允许目录与完整来源列表，工作线程读取/解析文件，异步网络读取边接收边限制容量。解析每个文档自己的相对引用；取消使用代次隔离，HTTP重定向仍校验来源和HTTPS降级。网络请求禁用自动Cookie及认证缓存复用，阻止同主机跨端口隐式转移。导入来源页显式启用，文档凭据不继承。
- `OAuthLoginSession` 使用独立认证网络管理器和独立`ProtocolDebugSession`，认证、定义读取与业务请求拥有不同活动对象。它参与主窗口开始守卫、状态栏、项目上下文和退出取消。系统浏览器授权、本机随机端口回调、唯一state、PKCE S256、授权码交换和显式refresh已接入认证页。OIDC发现校验issuer和端点；不认证ID token身份。
- multipart保留文件行的类型、必填属性和媒体类型提示，右键选择文件。修复前版UTF-8转换损坏二进制的问题，使用有界Base64参数跨越JSON接口，协议客户端还原原始字节。定义的文件default/example不会自动成为本地文件路径。媒体类型优先文档指定，其次扩展名；字段、文件名防止控制字符/引号注入。单文件与整包8MiB。
- `BackendApiSyncController` 按用户选择的来源和间隔触发检查，SHA256变化通知，失败指数退避，窗口关闭/项目变更/取消会停止。已补齐真实界面闭环：检查发现变化后更新主页面入口和窗口标题，预览携带完整mergeContext并由页面执行确认；上下文变化清空旧通知/快照并重建来源。变更提交复用原有草稿确认和原子合并流程，不自动发送或删除请求。
- 六组执行配置策略：名称、分类、地址/方法、参数/头、Body、认证。默认保留本地，可仅更新基线未编辑字段或显式采用远端。唯一operationId可匹配移动，歧义拒绝。差异页显示实际执行字段的前后值及冲突保留项，敏感值遮蔽。
- 修复复杂序列化中标量值含`=`被误当作键、数字/布尔被转为空、未声明JSON被意外展开的问题。对不支持的嵌套值和路径序列化明确拒绝自动转换。
- 保留OAuth公开端点配置，对外部引用URL中的查询凭据遮蔽；两类数据不会被混淆。
- 同步/定义获取对象在析构时取消活动但屏蔽自身状态通知，避免父窗口销毁子控件后，控制器的stop信号继续访问已释放标签。`native-gdb-1.txt` 定位实际栈；新增析构回归同时检查计时器状态通知、活动释放和延迟事件。
- 新OAuth、同步窗口使用共享深浅主题样式，保证字体、输入区和禁用色。
- 引用规范化与展开采用共享语境：literal 示例/默认值/扩展字段不读取，schema/ref 映射的键保留为属性名；支持各外部文档自己的相对与本地 Pointer 引用，并对展开文本及依赖排队限额。来源统一使用 Qt URL 序列化，支持 IPv6 origin。
- Schema 校验独立到 `openapi_schema.cpp`：补齐 JSON 数组、布尔 schema、类型联合、Unicode 长度、排他数值边界、multipleOf、对象与数组规则、条件组合和常用格式；32层/200000步及PCRE回溯限制。未支持关键字和 format 在说明中提示。新增请求解析测试验证违规数组和 false schema 被拒绝。
- 录制扫描与元数据提交增加独立短时 I/O 锁：扫描只在锁内读取最多64KiB，关闭文件后解析，避免 Windows 已打开 sidecar 妨碍 `QSaveFile` 原子替换。锁覆盖不同 Recorder 实例，不锁录制队列；另对原子替换的RenameError/PermissionsError最多4次重建临时文件并重试，间隔5/10/20ms，永久失败仍标记不完整并给出底层错误。新增双扫描器并发与128次轮转测试，逐项解码并核对全部原始字节；原有真实目录占用的失败注入检查继续执行。

## 验证记录

早期完整CTest为11/12，唯一session在180秒超时，停在`normalDisplayByteBoundAndSwitch`后。记录保存在`../validation/backend-api-phase3/before-ref-mask-and-merge-preview/ctest-all-driver.txt`。当时源码在验证期间继续修正，冻结检查明确记录`sourcesUnchanged=false`，该检查点不作为最终来源一致性证据。

第一轮独立新增闭环测试在修正重定向读取后通过：外部本地/网络引用、来源拒绝、容量限制、取消后无旧回调、错误state拒绝、授权码交换、refresh、OIDC发现、原始二进制发送、同步退避和本地编辑冲突。最终验证结果记录于`../validation/backend-api-phase3/final/result.json`；本轮失败和中间构建记录均保留。

最终12/12完整回归的来源稳定检查点保存在`../validation/backend-api-phase3/before-parameter-metadata-mask/result.json`。随后补充参数序列化schema的URL凭据遮蔽、multipart标签和认证活动进一步分离。下一轮完整回归11/12，session的`captureRotationAndDecoder`记录数1/5失败，保存在`../validation/backend-api-phase3/before-cookie-and-upload-default-fix/ctest-all-driver.txt`；不把前一轮12/12代替它。

最新引用与Schema集成检查在 `advanced-schema-final-2.txt` 为13/13；此前测试模板初始化失败仍保留。轮转问题在 `session-rotation-diagnostic/run-00.txt` 再现2/5；增加失败诊断后的40轮测试恰好全部通过，说明时间敏感性，不能据此认定原实现稳定。协调应用内部I/O后，并发扫描压力在 `session-concurrent-diagnostic/run-17.txt` 仍复现底层“拒绝访问”；引发文件占用的外部进程未确定。补齐有界重试后，`session-concurrent-retry/result.json` 记录40轮全部通过，原五记录和128次轮转的精确断言保留。

`before-catalog-retry-and-yaml-exception-fix/` 保存本轮完整回归10/12、录制失败及YAML异常捕获崩溃；session测试在已失败且停滞后由驱动显式终止，操作记录在 `session-failed-driver-intervention.json`，源码在诊断时变化因此冻结结果为false。YAML同一用例在带符号编译及重新生成的原Release/O3对象上均通过，精确根因未确定，不以改写断言回避；随后整个构建清理重建，并避免同目录并行启动多个构建驱动。`before-sync-dialog-destruction-fix/` 记录清理重建后的完整CTest 12/12、稳定源码，但1.5缩放高级对话框出现访问冲突，因此总体passed=false。GDB明确定位 `BackendApiSyncController` 析构调用stop发出stateChanged，回调在已删除的QLabel上setText；这份失败原样保留。控制器及获取器析构现取消活动而不通知已销毁界面；`destruction-focused.txt` 验证销毁不回调UI、释放活动并清除延迟事件，`native-destruction-replay/result.json` 记录1.5软件缩放下连续15轮授权/同步/合并/关闭及通知合并测试全部通过。完整回归和三种缩放随后重新验证。

最终当前源码的验证在 `../validation/backend-api-phase3/final/result.json` 全部通过：完整CTest 12/12、1/1.25/1.5软件缩放下授权/同步/合并和导入/刷新原生流程均成功，源码与可执行文件冻结检查均为true。新增高级集成套件14项通过，会话套件28项通过；源码使用清理重建53号构建及析构修复54号增量构建。

完整CTest的外部框架钩子默认未配置，因此另外启动了本机真实FastAPI 0.140.13/uvicorn 0.51.0临时服务，在同一构建运行 `realFrameworkAcceptance` 并通过。`framework-fastapi/result.json` 及wire收据确认获取实际OpenAPI、导入、填写路径参数、明确发送后仅调用GET `/api/users/42` 且200；测试结束服务已停止。此前FastAPI/Springdoc验证记录保留，不改写历史证据。

截图画廊在 `../validation/backend-api-phase3/gallery.html`，本轮63张截图。已生成独立本地开发包 `dist/PortBridge-backend-api-3` 和同名windows-x64 ZIP；仓库侧最终交付收据为 `../validation/backend-api-phase3/package-receipt.json`。4,751个归档文件解压哈希均匹配，107项源码输入核对一致；仅系统PATH下深浅主题8次部署启动和解压后4页面启动均成功，TCP/UDP各500帧环回完成且校验无误。backend-api-1、backend-api-2、readability版本和原始默认ZIP均保持原哈希。包内文档为归档生成时快照，最终ZIP收据单独保存在仓库；没有提交、推送或发布。

ZIP SHA256：`54690e1a8d8852f69fac3e2a34d29bf9e4e715a77e52a2dbba70272879415363`，大小218,935,274字节。

## 能力边界

OAuth当前为公有客户端Authorization Code + PKCE，refresh在同一窗口中显式执行；OIDC发现用于API access token，不提供JOSE/JWKS ID token身份验证。定时配置仅在本次打开的同步窗口中生效，不跨重启自动恢复。命名/动态引用、递归deepObject、多文件数组、嵌套multipart和完整JSON Schema规范合规仍是后续范围。软件缩放截图不替代任意物理DPI或干净Windows验收。
