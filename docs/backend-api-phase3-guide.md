# 后端接口第三阶段使用说明

第三阶段在原有 JSON/YAML 导入、合并和显式刷新基础上，增加受控外部引用、原生授权窗口、二进制文件上传、自动检查和字段分组合并。

## OpenAPI 3.2 和复杂参数

识别 OpenAPI 3.2.x 并映射现有支持的方法、参数、服务器和模型。版本识别不代表实现 OpenAPI 3.2 的全部新字段。

query 的 array/object 可使用 form、spaceDelimited、pipeDelimited、deepObject 和 explode；header 支持 simple 数组、对象和 explode。复杂值输入为 JSON 数组或对象，目前元素和属性须为一层字符串、数字或布尔值。值中的 `=`、`+`、中文、空格等按参数键和值分别编码。未经声明的普通字符串不会被当作 JSON 自动展开。Swagger 2 数组的 collectionFormat 支持缺省/显式 csv、multi（query）、ssv、tsv 和 pipes；未知格式及 header 的 multi 拒绝自动转换。复杂 path 序列化、allowReserved、递归 deepObject 仍会拒绝自动转换。

## 外部文件和 HTTP(S) 引用

在“获取后端接口”的来源页勾选“允许读取外部 $ref”，填写允许的 HTTP(S) 来源和本地目录；以分号分隔。HTTP(S) 来源按协议、主机和有效端口匹配，例如 `https://api.example.com:443`。文件按真实路径限制在目录内，不允许远端 file 主机。

获取器独立于业务请求，递归获取引用文档，并按每个文档自身来源解析相对引用和本地 JSON Pointer。文档访问凭据不会传给外部引用；引用网络请求禁用自动 Cookie 保存、发送和认证缓存复用，含相同主机不同端口的来源。默认最多32个文档，单个外部文档4MiB，累计16MiB，总时间30秒，每次网络请求5秒，最多2次重定向；重定向同样检查来源，HTTPS 不降级到 HTTP。TLS 使用 Qt 默认证书校验。网络内容边接收边限额，文件读取与结构解析在工作线程进行。取消、超时或上下文变化后旧结果不会提交。

当前支持 JSON Pointer 引用，命名 anchor、动态引用和自动引用认证协商仍不支持；失败会中止本次外部引用读取并显示原因。example/default/const/enum、扩展字段与 Example Object 的 value 内的 `$ref` 保留为字面数据，不触发获取。schemas/properties 等映射中的属性名也不会被误认作引用。预处理还限制节点、深度、待获取依赖数量及规范化后的总文本；来源地址很长或大量重复引用导致超预算时会明确拒绝。IPv6 来源使用带方括号的标准 URL。

## OAuth2 / OIDC

在 HTTP 请求“认证”页点击“OAuth / OIDC 登录…”。OpenAPI 的授权码 flow 会预填授权和 token 地址；OpenID Connect 的定义预填 discovery URL。也可手动填写。

1. OIDC 先点击“读取发现配置”，检查 issuer 与发现地址匹配，再核对返回端点。
2. 填写公有客户端 Client ID 和 Scope，点击“浏览器登录”。
3. 系统浏览器完成登录；回调只监听 `127.0.0.1` 的随机端口，路径为 `/oauth/callback`。
4. 验证唯一 state 后，用授权码和 PKCE S256 verifier 交换 token。错误 state 不发 token 请求。
5. 点击“应用 Bearer Token”才将 access token 填到当前请求；业务请求仍须另行发送。
6. 服务返回 refresh token 时，可在同一窗口点击“刷新 Token”。声明刷新地址时使用该地址，否则使用 Token 地址；窗口关闭后刷新凭据释放。重新读取发现配置、开始新授权或修改认证字段会清除旧凭据，取消或失败的新授权不会恢复旧凭据。授权构造会替换已有 state、client、redirect、scope 和 PKCE 保留参数，保留无关的服务端查询参数。

认证活动、定义读取和业务请求使用三个独立活动对象，认证另有独立网络管理器；它参与主窗口活动确认、状态栏、取消、退出和上下文校验。发现与 token 请求不自动保存/发送 Cookie，也不复用 HTTP 认证缓存。认证端点只允许 HTTPS 或本机 HTTP，不跟随认证请求重定向；响应上限256KiB，总等待2分钟。Token 不显示在认证日志，保存请求沿用原有凭据遮蔽。

本次实现公有客户端 Authorization Code + PKCE。不实现 confidential-client secret、password/client-credentials/device grants。OIDC 用于发现 OAuth 端点并取得 API access token；不会将未经 JOSE/JWKS 验证的 ID token 声明当作已认证身份。认证服务需要允许上述 loopback 回调地址。

## multipart 文件上传

导入 OpenAPI multipart/form-data 或 Swagger2 formData 后，文件行保存 `kind=file`。文件路径不从定义的 default/example 填入，必须明确选取或配置。在文件行右键选择文件，或者明确填写文件路径。导入、刷新和保存草稿不读取文件；解析可执行发送参数时才读取。

发送器保留原始字节，通过有界 Base64 参数交给协议客户端，再还原为二进制 multipart body。支持 NUL、非 UTF-8 文件；自动生成随机 boundary。媒体类型优先使用定义中的 encoding/contentType 或 contentMediaType，否则按文件扩展名推断，未知类型使用 application/octet-stream。必填字段和文件必须填写，字段名/文件名禁止换行、NUL、双引号注入。密码等敏感文本字段加入有界遮蔽样本，用于请求预览及响应回显；编码前拒绝已遮蔽的占位值，包括变量展开得到的占位值。单文件及整包均不超过8MiB。

目前每行一个文件或标量文本；多文件数组、嵌套 multipart 模型及复杂 part 编码保持说明，不自动转换。

## 自动检查、通知和失败重试

点击左侧“自动检查定义…”，选择项目记录的具体来源和1至1440分钟间隔，点击“启用检查”。打开窗口本身不通信，启用后立即检查一次，随后按间隔检查。窗口可保留在后台，期间主工作台仍可操作。启用期间来源和分钟间隔不可编辑；先暂停，再设置新间隔并重新启用。

检查只读取定义，不调用业务 API，不自动写入项目。SHA256 变化时记录通知、更新窗口标题及主页面入口提示，并启用“预览变更…”。确认流程复用原有未保存草稿处理、活动检查和原子合并。失败按2倍间隔退避，最高64倍，间隔最多24小时，成功后重置。日志保留64行。点击暂停、关闭窗口、项目/环境/版本变化或取消当前检查都会停止；重新启用须再次点击。配置不跨应用重启自动恢复，文档凭据和外部引用不默认启用。

## 更细粒度的合并

差异窗口增加名称、分类、地址/方法、参数/请求头、Body、认证六组策略：

- 保留本地：每次打开窗口均以此策略初始化，不接受待合并数据隐藏预设的覆盖策略，默认只更新说明。
- 更新本地未编辑字段：以导入时的执行基线作三方比较，冲突保留本地并计数；旧请求没有基线时保守保留。
- 采用远端：明确覆盖这一组本地设置。

可额外勾选“按唯一 operationId 匹配路径移动”。来源必须相同，operationId 匹配必须唯一；重复或多个远端匹配同一本地请求会拒绝合并。保留请求 ID、断言、提取规则、环境和运行值，远端缺失请求不自动删除。路径移动默认仍保留本地地址，地址策略须另行选择。

## Schema 检查边界

JSON 对象和数组请求体均按所选 JSON 媒体类型的 schema 检查。关联接口模型时，Content-Type 必须是定义声明的 JSON 媒体类型；切换到未声明的 +json 会明确拒绝，可在独立自由调试请求中使用其他类型。未显式填写 Content-Type 时按实际默认的 application/json 选择模型。支持布尔 schema、类型联合、nullable、required/readOnly、enum/const、Unicode 码点长度、pattern、minimum/maximum、两种 exclusiveMinimum/exclusiveMaximum、multipleOf、数组边界/uniqueItems/prefixItems/contains、对象边界/properties/patternProperties/propertyNames/additionalProperties/dependentRequired，以及 allOf/anyOf/oneOf/not/if/then/else。常用 format 检查包括 date、date-time、uuid、email、uri/uri-reference、ipv4/ipv6；email 为基础语法检查，不验证邮箱存在，其他 format 作为注释并显示提示。

检查最多32层、200000步；正则最多128种模式、模式4096字符、输入64KiB，每次匹配限制10000步和128层回溯。无效或超限正则拒绝继续发送，避免定义中的复杂模式长时间占用界面。校验不访问网络或文件。multipleOf 使用 JSON 数字的十进制往返表示做有界整数余数计算，不使用随数值增长的商容差；仍受 Qt 能保存的 JSON 数值范围及总工作预算限制。

敏感字段的 const/enum 字面值从公开说明、序列化元数据和持久化模型中移除，模型会标注这些约束未在本地执行，交由服务端验证。类型、长度和其他非敏感约束继续生效，不使用“已遮蔽”字符串代替真实的数值、布尔或枚举约束。

它仍是有界的常用关键字检查器，不是完整 JSON Schema 2020-12 合规实现。命名/动态引用、unevaluated 系列、dependentSchemas、旧版 dependencies/additionalItems、contentSchema/contentEncoding 和完整格式验证等仍需人工核对；识别到这些关键字时在导入说明中显示具体提示。没有 schema 的请求继续允许手动调试。
