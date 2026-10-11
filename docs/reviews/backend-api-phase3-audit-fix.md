# 后端接口第三阶段审核修复

本轮修复完成状态审核中的 F01–F11。修复范围是已交付功能的正确性与凭据隔离；原计划尚未实现的 client credentials、password、device grant 等能力继续列为未完成，不因本轮修复而改为完成。

## 最终行为

| 审核项 | 修复后行为 | 回归覆盖 |
| --- | --- | --- |
| F01 provider 凭据绑定 | 凭据记录 issuer、授权/token/refresh 端点、client 及项目上下文。开始 discovery 或新授权清除旧 grant；取消或失败的新授权不会恢复旧凭据。窗口编辑认证字段也清除凭据，活动中禁止编辑。 | A→B discovery、取消 provider/client 切换、发现失败、活动中拒绝第二请求、刷新来源绑定 |
| F02 multipart 遮蔽 | 编码前拒绝遮蔽占位值；敏感文本字段加入有界 credentialSamples，沿用预览与回显遮蔽。未解析成功的变量不继续读取文件。 | 明文与变量占位值、文件路径占位值、请求 Base64 预览、普通 echo 回显、既有二进制上传 |
| F03 敏感 schema 常量 | 从公开/保存模型及敏感参数序列化元数据移除 const/enum，以扩展标记和导入警告明确说明由服务端验证。保留类型、长度及布尔 schema。 | 嵌套组合、敏感参数、boolean/false schema、重复遮蔽幂等、解析→项目导出、保留合法实际值 |
| F04 隐藏合并策略 | 每次窗口使用显示的默认 keep 与未选中移动匹配初始化 candidate/plan；输入预置 options 不会隐藏选择覆盖。首次显示前重算差异。 | 真实 Qt 模态窗口默认保留、显式选择 remote 后执行一致 |
| F05 无效策略 | options 必须为对象；六组仅接受 keep/safe/remote，移动匹配仅接受 bool，未知字段与错误类型拒绝。 | 计划拒绝及 store 提交拒绝、revision 与全部请求不变、既有基线 safe/冲突与移动 |
| F06 Swagger collectionFormat | 缺省/显式 csv、multi、ssv、tsv、pipes 保留各自语义；multi 仅 query，未知格式拒绝自动转换。 | query CSV/重复/各分隔符、header 分隔符、既有 OpenAPI 3 style/explode |
| F07 multipleOf | 对 Qt 保存的 JSON 数值往返十进制表示做有界整数余数运算，不使用与商大小成比例的浮点容差。 | 大数 .5、常用十进制、小数非倍数、负数/0、极端指数、64 位奇数、工作预算 |
| F08 媒体类型 | 关联模型的 JSON Body 必须选定义声明的 JSON 类型；未声明 +json 明确拒绝。无定义的自由调试保持可用。 | 缺省 application/json、未声明类型、声明 vendor+json 校验、合法 body、自由调试 |
| F09 OAuth 保留查询参数 | 写入本次 response_type/client/redirect/state/PKCE/scope 前移除所有旧同名参数；无 scope 时删除旧 scope，保留无关 provider 参数。 | 唯一值、匹配本次 state/PKCE/client/redirect、无关 tenant 保留 |
| F10 refreshUrl | 声明时实际使用 refreshUrl，否则回退 tokenUrl；同样验证 HTTPS/本机 HTTP 与 credential binding。窗口预填并允许显式核对刷新地址。 | 实际 POST /refresh、正常 refresh、缺省回退、非本机明文地址拒绝 |
| F11 同步间隔 | 运行期间分钟控件与来源一起禁用，提示先暂停再修改。暂停后设置并重新启用。 | 原生窗口启动/暂停/重启、控件状态、只获取定义 |

## 验证与证据

新增八组回归函数位于 `tests/test_backend_api_audit_regressions.hpp`，由 `test_backend_api_advanced` 运行。高级套件已通过 **22 项，0 失败**，记录于 `../validation/backend-api-phase3/audit-fix/advanced-03.txt`。

原始独立审核探针重用新产品对象运行，11 项场景全部得到修复后的预期行为；[逐项结果](../validation/backend-api-phase3/audit-fix/probe-after/fix-result.json) 与 [原始输出](../validation/backend-api-phase3/audit-fix/probe-after/probe-result.json) 保存于独立目录。同步探针通过公开 controller API 缩短间隔，之后程序直接对禁用控件 setValue 不代表用户可编辑；本轮修复验收的是运行中控件不可编辑，原生回归还验证暂停后可以设置并重新启用。

第一次新增测试构建遗漏遮蔽辅助头文件，编译失败原样保留于 `build-01.txt`。第一次专项验证中一条断言要求错误文字包含连续“已遮蔽”，实际提示为“已被遮蔽”，回归改为检查“遮蔽”，其余行为断言保留；失败保存于 `focused-01.txt`。审核探针产品执行退出 0，但 Python 展示读取使用 Windows 缺省 GBK，无法解码新增 UTF-8 中文错误；修复驱动显式 UTF-8，保留记录于 `probe-driver-display-encoding.json`，已有产品结果逐项检查，无需为展示错误重复产品执行。

完整回归 **12/12**、高级套件 **22 项通过**、会话套件 **28 项通过**；1/1.25/1.5 软件缩放下原生/导入/合并流程及真实本机 FastAPI 验收均通过。源码 108 项与 EXE 冻结检查为 true，结果保存在 [修复版验证结果](../validation/backend-api-phase3/audit-fix/final/result.json)。FastAPI wire 记录确认只在明确发送后调用一次业务 `GET /api/users/42`，返回 200。

独立包已生成：`dist/PortBridge-backend-api-3-audit-fix/PortBridge.exe` 与 `dist/PortBridge-backend-api-3-audit-fix-windows-x64.zip`。系统 PATH（移除 QT 环境）部署深浅主题共八次启动及解压后四页面启动通过；4,915 个文件解压哈希一致；108 项源码输入一致；TCP/UDP 各完成/收到 500 帧且无校验或缺帧错误。[最终打包收据](../validation/backend-api-phase3/audit-fix/package-receipt.json) 记录新 ZIP SHA256 `9a4debe28b88ff5f726b91970fbd9d7a6fe0f862fb9451ad0f692d2ba1cf505a`，大小 224,129,603 字节。原始 backend-api-3、所有前序包及历史失败保持。包内文档为生成归档时的快照，本段最终 ZIP 收据在仓库单独补充，不重写归档。

## 边界

敏感 const/enum 的实际值不进入持久化请求模型，其约束不能在客户端继续执行；提示明确要求服务端验证，其他安全可公开的约束继续执行。multipleOf 的表示范围由 Qt JSON 保存值决定，不承诺恢复解析之前已经丢失的数值位数。未声明媒体类型在独立自由调试请求中可用。任意物理 DPI、干净 Windows、硬件串口和完整标准合规仍未验收。没有提交、推送或发布。
