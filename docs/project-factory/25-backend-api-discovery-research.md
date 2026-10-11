# 后端接口文档获取与 HTTP 调试集成调研

## 结论与本轮状态

用户希望在 HTTP 调试中取得后端框架提供的接口说明、参数与交互能力。本轮完成资料检索、仓库核对和实现方案决定；尚未修改产品源码或实现功能。

采用 **OpenAPI/Swagger 接口定义获取 + 原生说明浏览 + 请求模板导入**。框架适配负责找到定义地址，统一解析器负责接口语义，现有 HTTP 工作台负责实际发送。框架的网页用于帮助用户定位文档，OpenAPI 定义是接口说明的数据源。

三个入口：明确的文档 URL、本地 JSON 文件、服务基址与框架预设。默认优先明确文档 URL；服务基址方式仅在用户点击“获取接口”后按预设检查有限的文档入口。选定接口、导入和载入编辑器均不调用业务接口。

当前基线：`9ceb585e1539160f92874fcdd34b5c3f718decb2`。方案是当前代理基于官方资料和实际代码提出，未宣称独立代理审核或真实框架联调通过。

交互设计已补充至 [26-backend-api-ui-interaction.md](26-backend-api-ui-interaction.md)，包括三步窗口、分组获取、说明浏览、导入与编辑器衔接、异常恢复和可访问性。[离线交互原型](backend-api-prototype/index.html) 以示例数据演示流程，尚未接入正式应用。

## 已取得的官方证据

以下路径是官方默认配置或示例，均可能因上下文路径、代理前缀、分组名称或开发者配置而改变。不能凭某个地址返回 404 判断后端没有业务接口。

| 后端/组件 | 说明或交互页面 | 接口定义/分组入口 | 实际核实范围 |
| --- | --- | --- | --- |
| Spring Boot + springdoc | `/swagger-ui.html`，经配置可变 | `/v3/api-docs`、`/v3/api-docs/{group}`；`/v3/api-docs/swagger-config` 中的 `url/urls` | springdoc 官网 FAQ 的分组说明、properties 的 Swagger UI 配置 |
| Spring Boot + Knife4j | `/doc.html` | 当前 OpenAPI3 基于 springdoc；旧 OpenAPI2 基于 Springfox | Knife4j 快速开始明确区分 OpenAPI2/3 与其底层依赖 |
| Springfox / 旧 Swagger2 | `/swagger-ui.html` | `/v2/api-docs`，可带 `?group=...`；`/swagger-resources` | 官方示例中的重定向与 UI 资源接口；这些地址也可改写 |
| FastAPI | 默认 `/docs`，另有 `/redoc` | 默认 `/openapi.json` | 官方教程明确三个地址可分别改配或关闭 |
| ASP.NET Core | 可配 Swagger UI `/swagger` 或 Scalar `/scalar` | 内置 `MapOpenApi()` 默认 `/openapi/v1.json`；Swashbuckle 常见 `/swagger/v1/swagger.json` | 微软文档分别说明文档生成与交互 UI；内置 OpenAPI 包本身不附带交互界面 |
| NestJS + `@nestjs/swagger` | 示例 `SwaggerModule.setup('api', ...)` 对应 `/api` | 示例 `/api-json`；可用 `jsonDocumentUrl` 改配 | NestJS 官方文档源码；这不是所有 NestJS 项目固定的默认根路径 |
| Django REST Framework + drf-spectacular | 示例 `/api/schema/swagger-ui/` 或 `/api/schema/redoc/` | 示例 `/api/schema/`，须注意响应格式协商 | 项目文档明确 URL 由开发者登记，生成 OpenAPI 文档 |
| Gin + swaggo/gin-swagger | 示例 `/swagger/index.html` | 示例 `/swagger/doc.json`，URL 可配置 | 官方 README，当前所取文档说明生成 Swagger 2.0 |

Swagger UI 官方配置支持 `spec` 内联定义、`url` 单文档、`urls` 多文档和 `configUrl` 配置文档。页面 URL 不等于接口定义 URL；任意 HTML 不能直接作为 OpenAPI 解析。自定义 JavaScript、内联动态配置、代理、登录态会令页面自动识别不可靠。

Postman 官方导入文档将 OpenAPI 规范与生成的请求集合区分，并支持文件、文本、URL。这支持 PortBridge 同时保留说明模型和可编辑请求的设计，不能只生成一批没有说明的 URL。

Spring Boot Actuator `mappings` 官方返回示例包括路由、HTTP 条件和 handler 信息；它是管理路由信息，不能等同于完整的参数/响应 Schema。无 OpenAPI 的项目应先启用文档组件或提供定义文件，管理路由获取可作为以后单独的适配能力。

调研时 OpenAPI `latest` 返回 **3.2.1**，微软及 drf-spectacular 文档也已出现 3.2。第一期必须明确显示支持 2.0/3.0/3.1，不能把“所有 3.x”作为兼容承诺；3.2 文档提示未支持并给出转换/选择较低版本的建议。

## 仓库核对与影响

- `src/ui/http_project_store.hpp/.cpp`：已有项目、环境、文件夹、变量、运行敏感值、请求持久化与版本校验；请求总数最多 512，项目存储/导入上限 8 MiB，键值表最多 64 行，项目文件夹最多 128。新入口不能静默截断超限内容。
- `src/ui/protocol_debug_page.cpp`：已有“导入请求”和“导入项目”，目前只识别 PortBridge JSON。项目导入经过 `loadDraft → exportDraft → importProject`，可复用校验、遮蔽与最终原子写入，但每次导入会生成新项目/请求 ID，不能直接当作同步更新。
- 同文件 `draft()/applyDraft()`：当前重新构建并保存请求固定字段，尚无接口说明、Schema、参数类型/必填等元数据。单纯在转换结果中附加字段会在保存/再导出时丢失；必须补齐校验与往返持久化。
- `src/ui/http_request_resolver.cpp`：可复用环境变量、query/header、项目认证、JSON 与 URL-encoded Body。复杂 query 序列化、cookie 参数、multipart 文件并没有通用 OpenAPI 对应能力，必须显示支持状态。
- `src/ui/http_project_store.cpp::expandUrl()`：已有 URL 变量展开和路径值编码。OpenAPI `{id}` 需要映射到请求自己的路径参数，避免把各接口同名 `id` 都放进项目共享变量；需要在 resolver 中按请求参数完成展开并验证，复用已有编码逻辑。
- `src/protocol/http_client.cpp` 与 `WorkflowProtocolClient`：异步 HTTP、TLS 验证、CA 配置、取消、最多 8 MiB 响应、禁止自动重定向已有实现。文档 Body 超过 64 KiB 时不能依赖返回的 JSON `body` 字段，需在容量检查后解析有界原始 Body。
- `MainWindow::Impl::prepareManualProtocol()` 和 `ProtocolDebugSession`：已有活动确认、epoch/上下文校验。文档下载也是通信活动，应纳入同一管理；只为新 client 配置请求并不足以获得这些保护。
- `CMakeLists.txt` 已链接 Qt Network，但尚无 YAML 解析依赖。第一期使用现有 Qt JSON 能覆盖多数框架在线定义，YAML 后续评估独立依赖、许可证和解析容量。

## 第一期开工方案

### 用户流程

HTTP 请求库旁增加“获取后端接口”入口，打开原生对话框：

1. **来源**：接口定义 URL / 本地 JSON 文件 / 服务基址。服务基址方式可选“常见入口、Spring/Knife4j、FastAPI、ASP.NET、NestJS、Gin”等预设，也支持自定义定义路径。展示将访问的文档地址；输入或打开对话框不发请求。
2. **获取**：点击后异步读取定义或分组配置，展示 HTTP 状态、文档类型、候选分组和错误。仅先下载所选分组，不为所有分组自动下载整份定义。
3. **预览**：接口列表显示方法、路径、摘要、tag、弃用标记、可转为请求/仅可阅读状态；支持搜索和选择。详情显示参数位置、必填、类型、枚举、说明、请求体与响应模型/示例、认证要求、转换警告。
4. **服务地址**：明确选择 API server 和环境基址。OpenAPI3 处理 operation → path → root 的 server 优先级、相对 server 和 server variables；Swagger2 处理 `schemes/host/basePath`。文档下载地址与业务地址分别展示，允许用户改成开发环境，避免把文档地址或文档中生产 server 自动当作发送地址。
5. **导入**：第一期导入所选项到一个新项目，默认按首个 tag 建文件夹，其他 tag 保留在说明中。显示新建环境和请求数量，全部校验成功后一次写入。超过剩余 512 请求预算时要求减少选择；不静默导入前 N 条。
6. **调试**：选择导入的请求在现有编辑器修改参数、切换环境、设置认证，点击“发送”才发起业务请求。增加“接口说明”页签，与实际响应页签明确区分，文档中的响应示例不作为真实调试结果。

第一期默认新项目，可以复用现有事务性导入，保护原请求与本地编辑。合并到已有项目、刷新差异预览放在第二期；因此第一期重复导入明确视为创建副本，不宣称自动去重或同步。

### 解析与请求转换

| 内容 | 第一期决定 |
| --- | --- |
| 文档版本/格式 | Swagger 2.0、OpenAPI 3.0.x/3.1.x 的单份 JSON；严格版本与根对象校验；YAML/3.2 显示未支持 |
| 操作枚举 | `paths` 下显式支持 GET/POST/PUT/PATCH/DELETE/HEAD/OPTIONS；其他方法可以在说明里显示，但禁用转为可发送请求，不退化成 GET |
| 名称与组织 | `summary` 优先命名，缺失时方法+路径；保留 `operationId/tags/description/deprecated`。超长字段明确告知截取显示与容量规则 |
| 参数继承 | 合并 path-level 与 operation-level 参数，按 `(in,name)` 覆盖；解析参数/Schema 的本地 `$ref`，识别 JSON Pointer `~0/~1`，检测循环与深度 |
| 路径参数 | 新增请求本地参数字段/输入，必填缺失阻止发送；按所在路径编码，不引入所有请求共享的通用 `id` 变量 |
| query/header | 常见标量和明确实现的序列化方式映射到现有键值编辑器；默认值/示例与必填信息可见。复杂数组/object 的 `style/explode/deepObject` 等未支持方式标为仅可阅读，避免发送错误参数 |
| Body | 支持 JSON 对象/数组、文本和简单 URL-encoded form；优先明确 example，再 default，再受限 Schema 样例。排除请求中的 readOnly 字段；oneOf/anyOf 等歧义需明确选支或要求手工填写，不任意猜测；原始 JSON 标量 Body 需提示现有编辑器限制 |
| 文件/流等 | multipart 文件、二进制流、SSE、callback/webhook 可以展示说明，第一期不生成虚假可执行模板 |
| Schema | 有界树形或格式化 JSON 展示，保留类型、required、enum、format 与说明；第一期不宣称完整 JSON Schema 校验器或代码生成器 |
| 认证 | Basic/Bearer 复用现有认证；API key 映射支持的 header/query，值用待配置的敏感运行变量。支持 operation security 覆盖、`security: []` 取消认证，识别 AND/OR。OAuth2/OIDC、cookie 认证或无法表示的组合只展示要求，不自动登录或误报已配置 |
| 说明渲染 | 使用 Qt 原生控件；文本/受限 Markdown，不加载远程图片、脚本、链接资源；示例中的敏感字段沿用遮蔽策略 |
| `$ref` | 第一期仅当前文档内引用；外部文件/URL 不自动访问。受影响的操作标为仅可阅读且解释缺失引用，其他操作仍可选择 |

### 建议代码分层

以下均为拟新增职责，文件尚未创建：

- `openapi_document`：纯解析器，JSON → 有界文档/operation 模型，不访问网络、不写设置。
- `backend_api_discovery`：有限候选生成、Swagger/springdoc/Springfox 分组配置读取、定义下载、取消与结果快照。可复用 `WorkflowProtocolClient` 的传输，控制器必须登记活动所有权并检查上下文；其结果独立于业务请求历史，不触发业务响应提取规则。
- `openapi_request_mapper`：所选 operation + 明确 server + 用户参数选择 → PortBridge 请求模板和转换警告，不发送、不提交。
- `backend_api_import_dialog`：来源、获取状态、分组、接口预览、服务地址与导入选择。
- `ProtocolDebugPage/HttpProjectStore`：经现有未保存编辑守卫与数据校验导入；补齐说明、来源、请求本地路径参数的保存/加载/复制/导出链。
- `http_request_resolver`：支持新的请求本地路径参数；沿用其现有认证与 Body 规则。

来源元数据记录文档身份、分组、原始 method/path、operationId、文档版本/指纹，以备第二期差异同步。来源 URL 必须去除认证与敏感查询值，下载 Token 不保存到项目，也不隐式继承为业务接口 Token。

可选字段扩展现有请求/项目格式需全链验证。旧文件仍可读取；旧版应用不保证能保留新说明，导出/降级行为必须在实现时写明。不得把两种不同的数据分别写入设置而导致请求存在、说明丢失的半提交。

### 活动和容量规则

- 启动、浏览、文件解析、选择接口、导入和编辑保持静默；只有用户点击在线“获取”才下载文档，只有点击“发送/运行”才调用业务接口。
- 下载采用现有活动切换确认；用户保留当前通信时不启动下载。确认前后检查活动 epoch、项目/环境 ID、revision；关闭对话框/取消后迟到结果不写入项目。文件模式不需要打断活动，最终提交需满足导入空闲约束。
- 服务基址保留输入的 context path，不猜测端口或扫描其他主机。候选文档/配置 URL 总数建议最多 12，依次请求、并发 1，总计 30 秒 deadline，单请求最多 10 秒；这些是设计预算，尚未实测。
- 文档 Body 上限 8 MiB，分组配置更小（建议 256 KiB），累计收取 Body 上限 16 MiB。JSON 树解析/生成另有节点、深度、字符串、操作数预算（建议 100,000 节点、32 层、2,000 个预览 operation），防止小输入大量展开；持久化仍服从全局 8 MiB/512 请求/64 行/128 文件夹限制。精确峰值内存需实施阶段验证。
- 大文档解析与模型构建放有界后台任务，不在 GUI 线程长时间运行。UI 使用模型视图和按需详情，避免每个字段创建一套控件。
- TLS 验证和自定义 CA 沿用现有链路。重定向第一期展示目标让用户重新获取；跨源分组地址展示并由用户选择，不把源站凭据自动带到新 origin。
- 401/403 提示文档鉴权，404 提示入口可能关闭/改配，200 HTML 提示收到页面/登录页而非定义；网络错误、超时、过大、无效 JSON、未支持版本分别说明。
- 本机回环与私网地址是后端联调正常目标，不套用网站服务端 SSRF 的私网禁用规则；边界是显式目标、有限文档获取、凭据隔离和不执行任意引用/脚本。

## 实施顺序与验收

1. 先做纯 JSON 解析、兼容范围判定、受限本地引用与转换模型；配小型 Swagger2/OpenAPI3.0/3.1 fixture。
2. 增加原生文件/URL 获取预览，服务基址预设、Springdoc/Knife4j/Springfox 分组选择；接通活动守卫和取消。
3. 增加说明页签、请求本地路径参数、原子新项目导入与元数据往返；接入已有 HTTP 发送与环境能力。
4. 用本地可控服务验证定义下载与业务请求次数，再以实际 Springdoc/Knife4j 与 FastAPI 项目联调；未运行真实框架前仅报告 fixture 兼容。

验收必须覆盖：

- 打开/选择/导入/保存零网络；在线获取只命中文档候选，未访问业务路径；导入后明确发送才有业务请求。
- 基址/context path、Swagger2 host/basePath、相对 server、operation server、server variables、多分组、自定义文档路径。
- path/query/header 必填、路径值中的中文/斜线/空格、参数覆盖、本地 refs/循环 refs、不同操作同名参数隔离。
- JSON/form 示例、readOnly、不同 content type、文档示例与实际响应区分；未支持参数/认证/Body 不伪装成功转换。
- 密钥示例与下载认证不进入项目文件/导出/日志；环境切换不搬运 Token。
- 401/403/404/HTML/无效格式/3.2/超限；关闭、取消、迟到回调；项目在获取期间变化时不误写。
- 超过请求预算不部分提交；导入失败原库不变；说明和请求在保存、载入、复制、导出后保留一致。
- 深浅主题、1024×768、软件缩放 1/1.25/1.5 下可读、滚动和操作完整；活动通信确认保留原协议语义。

第二期再做 YAML（成熟库、许可证和别名/深度限制）、显式刷新差异/合并已有项目、外部引用受控解析、OpenAPI3.2 及复杂参数/认证/multipart。刷新不得覆盖本地 Body、认证、断言与提取规则，必须把文档变更与用户编辑分开处理。

## 来源与证据

- [OpenAPI 3.1.1](https://spec.openapis.org/oas/v3.1.1.html)、[最新 OpenAPI](https://spec.openapis.org/oas/latest.html)、[Swagger2](https://swagger.io/specification/v2/)、[引用规则](https://swagger.io/docs/specification/v3_0/using-ref/)。
- [Swagger UI 配置](https://swagger.io/docs/open-source-tools/swagger-ui/usage/configuration/)。
- [springdoc FAQ](https://springdoc.org/)、[properties](https://springdoc.org/properties)、[Springfox](https://springfox.github.io/springfox/docs/current/)、[Knife4j](https://doc.xiaominfo.com/docs/quick-start)。
- [FastAPI 地址设置](https://fastapi.tiangolo.com/tutorial/metadata/)。
- [ASP.NET 文档生成](https://learn.microsoft.com/en-us/aspnet/core/fundamentals/openapi/aspnetcore-openapi?view=aspnetcore-10.0)、[Swagger UI/Scalar 集成](https://learn.microsoft.com/en-us/aspnet/core/fundamentals/openapi/using-openapi-documents?view=aspnetcore-10.0)。
- [NestJS 官方文档源码](https://raw.githubusercontent.com/nestjs/docs.nestjs.com/master/content/openapi/introduction.md)；取自 master 快照，SHA256 在回执，未固定提交。
- [drf-spectacular](https://drf-spectacular.readthedocs.io/en/latest/readme.html)、[gin-swagger](https://github.com/swaggo/gin-swagger)。
- [Postman 导入](https://learning.postman.com/docs/getting-started/importing-and-exporting/importing-data/)、[Spring Actuator mappings](https://docs.spring.io/spring-boot/api/rest/actuator/mappings.html)。

原始文本和结果在 `docs/validation/backend-api-research/`：`receipt.json`、`supplement-receipt.json`、`additional-receipt.json`。24 次检索/取文中 19 次成功，4 次 Brave 搜索及 NestJS 站点直连失败；NestJS 随后由官方仓库源码核实。失败输出保留，不当作成功证据。技能的内容工具不提供 HTTP 状态及最终重定向 URL，相应回执留空，不虚构 200；直接取得的 NestJS 源码另有 HTTP 状态。规范全文已取得，调研阅读重点是版本、参数、server、security 和引用语义，未宣称逐条完成规范一致性审计。
