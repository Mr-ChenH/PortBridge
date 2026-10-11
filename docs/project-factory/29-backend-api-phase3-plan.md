# 后端接口第三阶段计划

## 目标

在一期 Swagger/OpenAPI 导入和二期 YAML、合并、显式刷新基础上，补齐复杂 OpenAPI 请求建模和受控同步能力。所有新能力继续使用明确操作、独立文档凭据、上下文校验、容量限制和原子提交。

## 子阶段

1. **版本与引用基础**
   - 支持 OpenAPI 3.2.x 版本识别和现有 JSON/YAML 映射。
   - 允许调用方明确提供已读取的外部文档，按来源和 JSON Pointer 解析 `$ref`。
   - 后续增加文件或 HTTP(S) 获取器；必须由用户启用、限制来源、跳转、大小、深度、总时间和引用数量。

2. **复杂请求参数与上传**
   - query/header 的 array、object、`style`、`explode`、`deepObject` 和兼容的 path 序列化。
   - multipart/form-data 的文本、数值、布尔、文件字段模型；文件只能由用户选择或明确配置，导入和刷新不读取本地文件。

3. **认证流程**
   - OAuth2 authorization code、client credentials、password 和 device authorization 的受限配置。
   - OIDC discovery、授权回调状态/PKCE、token 刷新和遮蔽持久化。
   - 文档获取凭据、业务请求认证和 OAuth token 分开保存。

4. **Schema 与验证**
   - JSON Schema 2020-12/3.1 常用组合、类型、枚举、边界、格式和对象约束。
   - 请求示例检查、响应断言提示和导入警告；不能验证的关键约束保持可见警告。

5. **同步与差异合并**
   - 用户启用后按来源和时间表执行受控后台检查；后台检查不调用业务 API。
   - 变更通知、暂停/取消、来源版本和失败记录。
   - 更细粒度的重命名、移动、参数和认证冲突策略；默认保留本地运行配置，提交仍需差异确认。

## 当前进度

**状态：受限实现已打包，原计划未完成；完成审核不予接受。** [完成状态复核](../reviews/backend-api-phase3-completion-audit.md) 保存 11 项可复现问题或策略缺口。任务 `TODO-d9fc71cc` 重新标为 open。审核中的 F01–F11 已由 [审核修复](../reviews/backend-api-phase3-audit-fix.md) 更正，独立原始探针与新增回归验证；完整新证据使用 `audit-fix/` 目录，修复包使用 `backend-api-3-audit-fix`。原计划列出的 client credentials、password、device grant 仍未实现，任务继续保持 open。历史验证与包保留。

已接入本阶段计划中的核心原生闭环：

- OpenAPI 3.2.x 识别和现有 JSON/YAML 导入映射；
- 显式外部文档表和 JSON Pointer 引用展开，缺失引用保持警告；
- query/header 的 array、object、`style`、`explode`、`deepObject` 第一版；
- multipart/form-data 文本字段和文件字段模型，文件读取和整包发送限制为8MiB；
- OAuth2/OIDC flow、PKCE state/verifier/challenge、授权 URL 和 token 遮蔽数据模型；
- 有界 Schema 检查器已扩展布尔 schema、类型联合、nullable、Unicode 长度、排他边界/multipleOf、对象/数组规则、组合和条件、常用格式；未支持约束显示警告。
- 外部文件与 HTTP(S) 引用获取器、独立认证活动的 OAuth/OIDC 浏览器回调/PKCE/交换/刷新，以及显式启用的同步/退避/通知/预览均已接入；默认不自动合并执行字段。
- 六组字段策略和唯一 operationId 的移动匹配已接入三方基线比较及冲突展示。
- 录制目录扫描与元数据原子替换的文件访问竞争已加短时 I/O 协调和128次轮转并发扫描测试。

完整回归、三种软件缩放下的原生截图、冻结源文件及本地部署结果在 `docs/validation/backend-api-phase3/` 保留。公有客户端授权码以外的 OAuth grant、完整 OIDC 身份验签、任意 JSON Schema 2020-12/OpenAPI 3.2 合规、命名/动态引用、复杂嵌套参数和跨重启定时配置仍为后续范围；不以版本识别或本次原生闭环代替这些能力。

## 不变约束

启动、导入、浏览、刷新和后台检查不调用业务接口；外部引用不会自动访问任意主机；凭据不跨文档来源或业务请求转移；历史失败和验证记录保留；所有新预算必须小于现有项目、文档和请求限制。
