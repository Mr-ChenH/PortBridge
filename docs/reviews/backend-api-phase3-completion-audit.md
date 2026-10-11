# 后端接口第三阶段完成状态复核

## 结论

**后续修复状态：** F01–F11 已在独立修复构建中更正，并由原始探针和新增回归验证；见 [审核修复报告](backend-api-phase3-audit-fix.md)。本文的缺陷描述及 `completionAccepted=false` 对应原始 backend-api-3 审核快照，作为历史证据保留。原计划未实现的 grant 等能力仍未完成。

**完成声明不予接受（`completionAccepted=false`）。** `backend-api-3` 已交付一个受限实现，既有验证与打包收据有效；原计划尚有未实现范围，而且已交付实现存在下面的可复现缺陷。既有 12/12 CTest 和打包通过记录不能代替这些新增场景的正确性验证。

本次仅修改审核探针、报告与任务状态，未修改产品源码、可执行文件或发布包，也未提交、推送或发布。

## 证据与方法

- 最终扩展探针：[extended-sync-final/probe-result.json](../validation/backend-api-phase3/completion-audit/extended-sync-final/probe-result.json)。它重用 `build/workflow-product` 的现有产品对象，单独编译审核入口；编译与运行日志同目录保存。OAuth 使用临时本机服务和 `AUDIT_*` 合成凭据，未启动系统浏览器。请求解析场景仅生成参数，不向示例业务地址发送请求。合并场景操作临时项目存储，并实际打开 Qt 模态合并窗口、读取控件值、点击确认及读取提交结果。
- 第一轮探针：[probe-result.json](../validation/backend-api-phase3/completion-audit/probe-result.json)。中间扩展证据保留于 `extended/` 与 `extended-ui/`，没有覆盖初始证据。
- 本轮完成状态汇总及探针源码/驱动快照：[extended-sync-final/audit-result.json](../validation/backend-api-phase3/completion-audit/extended-sync-final/audit-result.json)，包含 11 项行为复现检查和同目录文件 SHA256。
- 交付一致性：[extended-sync-final/evidence-result.json](../validation/backend-api-phase3/completion-audit/extended-sync-final/evidence-result.json)：107 项冻结输入无差异，当前构建/部署 EXE 与已验证 EXE 一致，4,751 个部署文件与清单一致，ZIP 校验、清单与收据哈希一致。既有 advanced 套件再次通过，退出码为 0；第一轮一致性证据同样保留于上级目录。
- ZIP SHA256 仍为 `54690e1a8d8852f69fac3e2a34d29bf9e4e715a77e52a2dbba70272879415363`。这些事实说明新增发现适用于已经交付的源码和构建；不表示新增问题已经修复。

## 可复现问题

P1 表示凭据隔离或遮蔽问题，应优先处理；P2 表示执行配置、协议行为或校验边界问题。共 11 项，其中 F02、F04、F05、F09、F10、F11 为本轮新增。

| ID | 级别 | 触发与观察 | 位置 |
| --- | --- | --- | --- |
| F01 | P1 | 从 A 获得 refresh token 后，对 B 完成 discovery，再点击刷新：A 的 refresh token 被 POST 到 B 的 token endpoint。`foreignProviderRefreshTokenSent=true`。 | `src/ui/oauth_login.cpp`：`discover()`、`refresh()`、`Impl::exchange()` |
| F02 | P1 | multipart 文本字段 `password=AUDIT_MULTIPART_PASSWORD` 被正常解析，但 `credentialSamples={}`；使用应用的 `collectSecrets/redact` 后，普通 `echo` 字段仍显示原密码，Base64 请求预览也原样保留。将密码值改为 `[已遮蔽]`，解析仍成功。 | `src/ui/http_request_resolver.cpp:351`、`:393`、`:420`、`:447`；`src/ui/protocol_debug_page.cpp:1839` |
| F03 | P1 | `safeMetadata()` 对 `properties.password.default` 遮蔽，却保留同一 schema 的 `const` 和 `enum` 字面值。探针输出包含两种合成敏感值。 | `src/ui/openapi_document.cpp`：`safeMetadata()` |
| F04 | P2 | 待合并数据预带 `matchOperationId=true,address=remote`；合并窗口的地址策略显示 `keep`，移动匹配框也按默认初始化。直接确认后，本地 URL 从 `/old` 改为 `/new`。`mergeUiDisplayedKeep=true`、`mergeUiAccepted=true`、`mergeUiActualUrl=.../new`。 | `src/ui/backend_api_merge_dialog.cpp:60`、`:206`、`:247` |
| F05 | P2 | 合并地址策略传入未知值 `invalid-mode`：没有报错，`params.url` 被更新为远端 `/new`，`editor.baseUrl` 却仍为本地 `/old`。 | `src/ui/backend_api_merge.cpp:123`、`:157` |
| F06 | P2 | Swagger 2 数组 query 参数声明 `collectionFormat=csv`；导入 metadata 为 `explode=true`，解析 `[1,2]` 得到 `ids=1&ids=2`，应为 CSV `ids=1,2`（允许 URL 百分号编码）。 | `src/ui/openapi_document.cpp`：参数序列化 metadata；`src/ui/http_request_resolver.cpp`：`serialize()` |
| F07 | P2 | `multipleOf=1` 对可准确表示的 `10000000000.5` 返回通过。相对 quotient 的容差随数值增长，接受了明显非整数倍。 | `src/ui/openapi_schema.cpp`：`multipleOf` 分支 |
| F08 | P2／策略缺口 | 仅声明 `application/json` 的对象 schema 要求 `id`：Body `{}` 正常被拒绝；显式改为未声明的 `application/vnd.audit+json` 后，同一 Body 被接受，没有提示 declared schema 未执行。`undeclaredJsonMediaBypassesSchema=true`。 | `src/ui/http_request_resolver.cpp`：JSON Body 的媒体类型与 schema 选择 |
| F09 | P2 | authorization endpoint 的已有查询串含 `state`、`redirect_uri`、`code_challenge`、`client_id` 时，构造器继续追加本次参数；前三项各出现两次，首个 state 仍为已有的 `FOREIGN_STATE`。 | `src/ui/oauth_flow.cpp:76`：`authorizationUrl()` |
| F10 | P2 | 同一 provider 配置 `tokenUrl=/token,refreshUrl=/refresh`，取得 token 后刷新仍请求 `/token`，声明的 refresh endpoint 未使用。`declaredRefreshEndpointIgnored=true`。 | `src/ui/oauth_login.cpp`：`Impl::exchange()`；`src/ui/oauth_flow.cpp`：`fromScheme()` |
| F11 | P3 | 同步窗口运行期间间隔控件仍可编辑。将显示值改为 1440 分钟，底层原间隔继续生效；有界探针通过公开 controller API 把旧间隔缩短到 1 秒，改控件后仍观察到连续两次后续检查。 | `src/ui/backend_api_sync_dialog.cpp:56`、`:122`、`:134` |

### 影响与修复要求

**F01：provider/client 绑定。** 网络管理器独立和 Cookie 隔离没有阻止同一登录对象把旧凭据带到新 provider。凭据必须绑定取得它时的 issuer、token/refresh endpoint 和 client 身份；发现或授权切换应清空或拒绝使用不兼容的凭据。需要覆盖 discovery 切换、client 切换、重新授权失败及取消后再刷新，而不仅是单一 provider 的正常刷新。

**F02：multipart 遮蔽及占位符守卫。** 当前 urlencoded 分支记录敏感 form 文本，multipart 分支没有等价处理；最后的占位符检查看到的是 Base64，无法识别里面的 `[已遮蔽]`。应在编码前检查字段值并收集有界敏感样本，让请求预览、响应回显及历史展示沿用现有遮蔽契约。探针验证的是实际解析/展示函数及其输入快照，未向真实业务服务发送密码，也未声称任意上传文件的内部内容都能被识别为秘密。

**F03：schema 字面值。** 需要对敏感属性的 `const/enum` 做一致遮蔽，并保留约束值的 JSON 类型。展示/导出遮蔽与执行校验要有明确边界，不能简单把执行用常量替换为字符串占位符，导致合法请求再也无法通过。

**F04：显示策略与提交策略一致。** `candidate/plan` 从传入 options 初始化，而控件显示默认值；`recompute()` 仅绑定后续控件变化，首次进入窗口未同步。应在窗口首次展示前同步 candidate、控件、差异和提交结果，默认保留规则不能被隐藏的预置 options 改写。此问题需要传入数据已有 options；普通 OpenAPI 导入生成的默认 candidate 未必触发。探针已验证真实模态窗口提交，超出单纯代码推断。

**F05：策略 allowlist。** 对 `keep/safe/remote` 之外的值及错误类型应整体拒绝。当前通用字段分支与地址特殊分支使用了不同的判断方式，形成部分覆盖。回归还应核对拒绝时 revision、存储文件及全部执行字段都没有改变。

**F06：Swagger 2 语义。** CSV（包含缺省 CSV）、multi、ssv、tsv、pipes 应各自映射并测试；无法支持的格式应明确禁用或警告。不能仅通过设置 OpenAPI 3 的缺省 `form/explode` 代替 `collectionFormat`。

**F07：数值精度。** 容差不能增长到足以容纳半个整数。应采用精度有界的数值表示/计算，或在无法可靠判断时明确拒绝或提示；覆盖整数倍、非整数倍、常见小数与支持范围边界。此处输入本身可由 double 精确表示，因此不是无法恢复的原始 JSON 精度问题。

**F08：媒体类型策略。** 自由调试允许修改请求头，未声明的 `+json` 不一定与声明的 `application/json` 具有相同模型。应明确选择：拒绝未声明类型、清楚提示脱离模型校验，或对约定的兼容类型使用明确 fallback。需要保留自由调试行为和用户知情，不能把 JSON 语法检查等同于完成 schema 校验。此项已证明校验空档，最终行为仍需要产品策略决定。

**F09：保留参数去重。** 构造授权地址前，应移除/拒绝与本次授权生成值冲突的保留参数，再写入唯一的 response type、client、redirect、state、PKCE 和 scope；保留无关 provider 参数。探针只证明重复参数与顺序，未证明 state 校验或 PKCE 已被成功攻击。服务端可能拒绝重复参数，也可能取首项；两者都不能保证本次生成值生效。

**F10：refresh endpoint。** 配置 refresh URL 时应明确使用及验证它；未配置时再回退 token URL。修复必须同时遵守 F01 的 provider/client 绑定，不能让 refresh URL 成为额外的凭据跨来源通道。

**F11：同步间隔的显示与生效。** 只在“启用检查”时读取分钟控件，运行中修改没有连接到 controller。应禁用运行中编辑并注明暂停后设置，或实现明确的重新排程。探针先启动本地定义检查，通过公开 `setIntervalMs(1000)` 缩短等待；第一次检查完成后把分钟控件改为 1440，随后仍连续观察到第 2、3 次检查。`syncFirstCheckFinished=true`、`syncIntervalEditorEnabled=true`、`syncContinuedShortIntervalChecks=true`。这验证了设置未传递，未等待一天，也未把测试用 1 秒间隔描述为产品正常分钟设置。

## 本轮其他检查

- **合并保留与冲突**：既有测试覆盖基线、safe 模式保留本地编辑、显式 remote 及唯一 operationId 移动匹配；默认无预置 options 的正常路径未发现新的覆盖问题。F04/F05 是新增的策略初始化和无效输入边界。
- **后台同步**：代码与既有原生测试确认显式启动、定义获取、失败退避、项目/环境/revision 检查、待预览结果、再次确认后合并及关闭取消。不是跨重启调度器。F11 已实际验证运行中间隔设置不传递；其他通知/来源切换组合未穷尽验证。
- **本地上传读取**：检查了导入生成、模板保存及解析发送路径。文件 default/example 不写入本地路径；导入、刷新、保存模板没有打开上传文件。`QFile::readAll()` 位于实际解析 multipart 文件行的发送准备路径；文件路径需要用户配置。F02 是文本字段的遮蔽问题。
- **外部引用**：检查了来源/目录 allowlist、canonical 路径、手动跳转和 HTTPS 降级检查、单文档/总量/数量限制、禁用自动 Cookie/认证缓存、取消代次及 literal 引用语境。既有网络/文件引用、容量、取消与 literal 测试仍通过。本轮未新增已复现的越界读取问题；不代表命名引用、动态引用或完整标准合规已经实现。

## 原计划与当前交付的差距

计划的认证子阶段明确列出 authorization code、client credentials、password、device authorization。当前只实现公有客户端 Authorization Code + PKCE 与 refresh；其他三种 grant 没有独立执行路径。把这些继续列为后续范围，不能同时将原计划标记完全完成。

OpenAPI 3.2 是版本识别及已有映射延伸；JSON Schema 是有预算的常用子集；外部引用为受控 Pointer；参数为有限深度序列化；multipart 不涵盖嵌套模型和多文件数组。完整 OIDC ID token JOSE/JWKS 身份验证、完整标准合规及跨重启调度不在当前交付声明内。计划仅要求常用 Schema 与 3.2 识别，不能把这些子集能力错误提升为完整规范支持。

## 后续验收条件

1. 优先修复 provider/client 凭据绑定、multipart 遮蔽及 schema 敏感字面值。
2. 修复合并显示/提交策略一致性及策略 allowlist，补齐 CSV、multipleOf、OAuth 查询参数和 refresh endpoint 回归。
3. 明确媒体类型切换策略，补齐提示/拒绝/fallback 的对应回归；修复运行中同步间隔的显示/生效边界并补查其他 UI 状态组合。
4. 将不实现的原计划 grant 等项目列为未完成，或另行明确调整计划范围；任务保持 open。
5. 产品源码修复后生成新目录的完整测试、原生、框架及打包证据。现有通过和失败记录、发布包均保留，不能被新结果覆盖。
