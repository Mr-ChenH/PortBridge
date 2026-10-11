# JSON 展示研究与改版建议

推荐方向：在一个响应 Body 区域内提供 **格式化文本 / 结构树 / 原始文本**，保留独立 HEX；常态默认着色文本，查深层字段时切结构树。搜索、路径、局部复制和明确的内容范围比增加更多顶级页签更能解决“看不懂、找不到、复制困难”。原型默认结构树是为了展示新交互，正式默认可记住上次模式。

[可交互原型](json-view-prototype/index.html) · [研究与截图对照](../validation/json-view-research/gallery.html)。本轮是研究/设计，未修改当前 Qt 程序或发布新的二进制。

## 研究依据

| 参考 | 官方资料/源码中的实际做法 | PortBridge 可以采用的部分 |
| --- | --- | --- |
| [Postman 响应结构](https://learning.postman.com/docs/use/send-requests/response-data/responses/) | Body按媒体类型自动识别，JSON语法着色；Ctrl+F搜索；JSONPath筛选与命中/无效表达式提示，Preview可将JSON/XML显示为表格 | 一个内容区的格式选择；搜索计数/上下一项；明确筛选中状态。首期不照搬AI可视化或自动加载URL |
| [Chrome Network JSONView源代码](https://github.com/ChromeDevTools/devtools-frontend/blob/main/front_end/ui/legacy/components/source_frame/JSONView.ts)、[官方Network参考](https://developer.chrome.com/docs/devtools/network/reference) | readonly ObjectTree；搜索命中时展开全部父节点；更换数据重置旧树/搜索；源码还有JSONP/宽松抽取等处理 | 查找结果自动定位、懒构建、原数据与视图状态分离。宽松抽取JSONP不是我们严格响应解析的目标，不直接移植 |
| [VS Code JSON](https://code.visualstudio.com/docs/languages/json) | 代码着色、格式化、对象/数组折叠、Go to Symbol跳属性；编辑器另有补全/Schema校验 | 请求Body编辑器：行号、着色、错误位置、格式化和折叠。响应只读，不加入误编辑/修复流程 |
| [svelte-jsoneditor](https://github.com/josdejong/svelte-jsoneditor) README与截图 | tree/text/table模式；路径导航、搜索、局部复制、长字符串Show more；数组默认渲染100项，其余分段；支持自定义lossless JSON解析器 | 树/文本互补、数组按段加载、长值单独展开、局部复制与路径；表格后续仅用于同类对象数组 |
| [Bruno Runtime Variables](https://docs.usebruno.com/variables/runtime-variables) | runtime变量视图在对象/数组原地展开，按变量路径保留折叠；一键复制primitive，容器复制pretty JSON，包括折叠容器 | 变量/响应选择状态对应路径；折叠不等于内容被截断；复制当前节点清楚且有确认 |

Bruno这里的来源描述的是变量视图，不能据此声称其所有响应模式具有相同功能。JSONEditor README宣称可处理512MB是它自己的能力，并未实测，也不转化成PortBridge容量承诺。Chrome源码来自main，保存内容哈希但不声称锁定release。官方资料的当前描述优先于历史博客/搜索摘要；本轮没有安装、登录或实时调用这些产品。

官方图片与检索/页面全文/可读取源码保存在 `docs/validation/json-view-research/`，下载回执记录URL、字节、时间及SHA256。原型不复制其产品图片或代码进PortBridge，图片仅做研究证据。

## 当前展示的问题

代码检查：`ProtocolDebugPage::build()` 的Body与JSON都是只读 `QPlainTextEdit`；`showEntry()` 对object/array把同一份previewValue文本分别填入Body/JSON。只有缩进，没有JSON词法着色、行号、结构导航、搜索计数和局部操作。

| 当前行为 | 影响 | 推荐行为 |
| --- | --- | --- |
| Body/JSON重复相同内容 | 用户不清楚两个页签有什么区别 | Body统一入口，内部选格式化/结构/原始；Headers/HEX继续独立 |
| 根object/array才认为结构化 | 合法 `false`、`null`、数字或字符串根值被当作“不是JSON对象/数组” | 解析成功状态与root type分开，保留合法标量；解析失败回文本并定位错误 |
| 预览最多32768字符、512节点、24层、数组100项，再序列化裁剪 | 深层/后部字段找不到；截断占位混在JSON中，用户可能把它当实际返回字段 | 数据保留/解析/索引/显示分别有预算；显示部分须明确标注范围，索引范围决定搜索说明，截断不伪造真实字段 |
| 只有全区域“复制预览” | 要取一个ID/子对象需手选，长内容容易选错 | 行/上下文菜单：复制值、子树JSON、JSONPath、JSON Pointer；全量与当前可见区分 |
| 长数组整段缩进 | 大量滚动、难比较、响应区拥挤 | 默认浅层摘要和成员数量，分段加载，后续同结构数组表格视图 |
| 无明确字段路径 | 嵌套email/id名字重复，不知属于哪项 | 选中时显示完整路径，查找命中展开到目标，特殊键正确转义 |
| 缺少格式/原文区别 | pretty JSON容易被误当原始字节 | Raw文本与格式化语义视图明确区分；顺序、数字表示、空白、重复键检查须保留原输入依据 |

本轮不简单提高32768预览阈值。那会把序列化/Widget更新变成更大的GUI工作，仍解决不了定位与复制。

## 推荐的展示与操作

**格式化文本**用于阅读完整小响应：JSON语法颜色、行号、缩进、括号/对象数组折叠、自动换行；Ctrl+F显示匹配数量和前后按钮，Enter下一项/Shift+Enter上一项。字符串、number、boolean、null用可辨颜色，并保留字面文本，不靠颜色区分。

**结构树**用于探索：`data: object {3 fields}`、`items: array [40 items]`；默认展开1–2层。字段类型保持用户要求的原始英文 `object/array/string/number/boolean/null`；实例中 `integer` 是Schema概念，不把实际number擅自改成Schema类型。JSON字段名/请求头名是结构标识，不能因为含token/api-key就变成“已屏蔽”，只遮蔽对应值。

单击字段显示路径及完整当前值，展开只是看子节点，不编辑数据。复制字符串“值”不带JSON引号；复制“子树JSON”保留引号和JSON编码；null/false/0/空字符串/空容器不混淆。折叠子对象仍能复制其当前显示策略下的完整容器，超过复制预算时应明确停止或异步导出，不把屏幕节选叫完整值。

**原始文本/HEX**用于核对网络数据：真正的原始源要来自保留的原始字节/解码结果，不能用 `QJsonDocument::toJson`重建再叫原文。隐藏敏感值时，文本已遮蔽就明确写“遮蔽后的文本”，不是逐字节raw。既有HEX原始字节遮蔽规则和开关继续有效，不为新模式开后门。

搜索字段名、路径和当前允许显示的值；命中深层字段自动展开父节点并定位，清除恢复原折叠状态。结果区分“当前完整索引无命中”和“已索引范围无命中，后续未扫描”；默认只读查看不执行JSONPath代码、eval或网络读取。JSONPath筛选后期引入受支持的明确子集，错误/零结果/正在筛选状态可见，筛选不改源数据。

长数组先20–100条并显示总数/已加载数量，可按段加载；长字符串先省略但可展开，右侧完整值可滚动，复杂嵌套不生成数千行Widget。JSON字符串包含HTML/URL时按文字呈现，不自动执行脚本或请求链接。

## 不同JSON场景的分工

- **真实响应JSON**：只读，记录身份/原环境/原值和字段路径对应同一次发送；模式切换/展开/查找不发请求。没有响应/未保留/截断各有空态。
- **请求Body**：编辑器，着色/行号/校验错误位置；格式化是明确操作且支持撤销，不把只读树直接替代输入。切换查看不能把格式化/遮蔽内容回写真实Body。
- **接口定义里的JSON示例**：标注“文档示例”，不能假装实际响应。Schema结构显示字段类型、required、description等，实例树显示实例value，两者不能混为一棵原始key/value dump。
- **项目/环境JSON变量**：小型原地折叠，复制/显示敏感开关遵从当前项目；修改草稿与实际生效值清楚区分。

## Qt原生实施路径

优先复用现有网络Session及不可变记录，新增 `JsonInspectionView`，用model-backed `QTreeView`、只读`QPlainTextEdit`与 `QSyntaxHighlighter`组合。首期建议：着色/行号/搜索/树/路径/局部复制/类型精确保留；表格、复杂JSONPath和树编辑后置。无需将生产Qt应用改为嵌浏览器或整套Monaco/Svelte。

推荐职责：

| 组件 | 职责/验收 |
| --- | --- |
| 原始来源快照 | 操作ID+记录ID+环境+原字节/完整性；旧历史绝不借用最新响应；UTF-8无效序列和截断说明 |
| 解析/范围 | 后台有界严格JSON解析，错误行列；对象/数组/标量/大数字精度能力明示；只读，不能自动修复 |
| model | 仅按需创建子节点，稳定segment path/JSON Pointer；不按字符串模糊拼接路径；显示计数不算入真实字段 |
| 搜索索引 | 同一快照/当前遮蔽投影，增量索引、取消/代次fence；命中树和文本互相定位；不泄露隐藏值 |
| text highlighter | 当前文本块增量着色；原文及格式化不要每次paint全量parse/serialize；独立滚动/换行/折叠 |
| 复制/导出 | 当前值/子树/path/current preview分别命名；超预算清楚；敏感显示开关同步影响全部操作 |

保持既有响应8MiB等保留/传输预算、历史预算和原1200msGUI检查。索引/展开/搜索/复制单独设上限、异步任务与迟到结果取消，不盲目调用整棵树expandAll。整页“最多100项”的现有预览不等于网络只收到100项；新的展示应把事实显示清楚。

JSON数值精度特别注意：JavaScript JSON.parse和Qt double各有边界，大于2^53的整数不能靠解析后的number再序列化做“精确复制”。原文本/lexeme应保留；若native解析器无法表示，提示并让用户查看原文，不擅自转为字符串、更不伪装成功。重复键、字段顺序、1.0/1e3等字面格式同样不能在格式化视图承诺字节等价。

## 原型范围与验证

本地原型包含：readonly tree/text/raw、对象数组摘要、浅层展开、数组20条按段加载、长值展开、搜索自动路径展开/上下项/清除恢复、JSONPath与Pointer特殊key、局部/全量复制生成、敏感值搜索复制一致、Ctrl+F、null/false/空字符串区分、invalid原文本回退、HTML仅作文字，以及深浅主题和1024窗口。

原型默认结构树；文本是着色+行号，没有生产级文本折叠、光标到节点映射或JSONPath筛选引擎。文本模式的查找以结构节点匹配/当前路径显示演示，不声称光标精确跳行。整个演示仅索引2000节点/深度24，数组加载是DOM分段，非native虚拟化性能证据；用户ID示例以字符串存储以免JS精度误导，不证明lossless number支持。无效JSON仅演示解析失败消息，不保证每个浏览器都有行列信息。

复制按钮记录应复制的内容并尝试系统剪贴板，浏览器权限失败会提示；自动化验证复制生成内容，不把它当实际OS剪贴板权限验收。隐藏时的Raw使用遮蔽投影且明确标签，显示敏感时才呈现内置原字符串；后续native保留逐字节来源。

浏览器验证与源码哈希见 [prototype/result.json](../validation/json-view-research/prototype/result.json)。研究过程中没有更改生产src/include/tests/cmake/CMakeLists、没有发送业务请求，没有生成新发布包，也没有commit/push/外部上传。
