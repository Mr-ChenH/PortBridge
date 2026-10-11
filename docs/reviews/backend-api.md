# 后端接口获取与 OpenAPI 导入：实施与验证

本轮将调研和交互原型落到正式 Qt Widgets 程序，新增 HTTP 专用“获取后端接口…”入口。来源获取、接口预览、导入设置三步创建新项目，并接入现有请求编辑、环境、保存/导出、路径解析和真实发送。用户未要求提交或推送，本轮源码与文档保留在工作区。

## 已实现行为

- Swagger2 / OpenAPI3.0、3.1 JSON：局部引用、servers与变量、方法/路径/tag、参数、请求体、响应模型及认证说明；无法可靠转换的操作保留为仅说明或带转换提示。
- URL、本地文件和框架候选入口；Swagger分组目录按用户操作读取，窗口内缓存已读取组，各组及隐藏勾选保留。
- 有界后台文件读取/JSON解析，异步HTTP定义获取；总预算、取消、上下文和代际检查，迟到结果不应用。
- 文档访问使用独立HTTP会话，凭据不写入业务认证和历史；改变origin清除旧站凭据，跨站组需确认后重新配置。
- 新建项目原子导入，未保存草稿有保存/放弃/取消选择；成功后切换项目、清除筛选并载入首个请求，业务请求未发送。
- 请求独立路径参数、片段编码、必填query/header/body/form和简单JSON顶层必填字段检查；说明快照、示例确认、模型树、原始定义和保存/导出/加载往返保留。
- 主窗口活动确认、退出和状态纳入文档获取；拒绝替换保留旧活动，本地读取不取消既有通信。

实现细节与预算见 [实施文档](../project-factory/27-backend-api-implementation.md)，操作见 [使用指南](../backend-api-guide.md)。

## 功能、原生UI与框架验证

[最终验证清单](../validation/backend-api-development/final/result.json) 包含源码冻结哈希、应用和测试可执行文件哈希以及逐次执行结果。

新 `backend_api` 套件记录12通过、0失败、1跳过，包含初始化/清理；被跳过的是需要外部服务地址的联调项，它随后分别在真实FastAPI和Springdoc服务上单独执行并通过。测试覆盖版本拒绝、引用、server/枚举与无效索引、脱敏、说明保存往返、真实路径编码、必填请求体、401/403/404/503/HTML/无效JSON恢复、取消/上下文变更、文件模式活动保留、跨origin凭据清除、主窗口拒绝资源替换、过滤勾选和实际原生导入。

Qt Windows软件100%、125%、150%分别执行原生交互测试，每档3通过、0失败，生成深浅主题共8张截图。已查看并修正弹窗背景、模型树背景、预览状态列、浅色选中行文字、说明阅读区和150%长按钮文字。该证据是软件缩放测试，不是任意显示器或物理Windows DPI认证。正式截图见 [原生图集](../validation/backend-api-development/gallery.html)。

真实框架验证：

| 服务 | 版本 | 验证 |
| --- | --- | --- |
| FastAPI / Uvicorn | 0.140.13 / 0.51.0 | `/openapi.json`获取、映射、导入，显式GET `/api/users/42`得到200和id=42 |
| Spring Boot / Springdoc | 3.4.5 / 2.8.8 | `/v3/api-docs/swagger-config`分组目录、`/v3/api-docs/users`定义、导入，显式GET `/api/users/42`得到200和id=42 |
| Knife4j UI | 4.5.0 | 同一Springdoc服务的`/doc.html`返回200 HTML，客户端读取其JSON定义来源；未执行UI脚本 |

[FastAPI服务端访问记录](../validation/backend-api-development/framework-fastapi/wire-receipts.json) 和 [Spring服务日志](../validation/backend-api-development/framework-springdoc/server-log.txt) 保留真实请求。Spring验证驱动额外只读访问了定义、目录和Knife4j HTML页；业务路由只在原生测试显式发送后出现。框架源码与版本声明保存在 `docs/validation/backend-api-development/framework-*`；Maven来源及SHA512校验保存在下载记录。

## 完整回归的限制与历史失败

首次最终完整CTest为 **10/11通过**。[完整日志](../validation/backend-api-development/before-footer-width-fix/ctest-all-driver.txt) 中 `session` 套件出现 `SessionTest::captureCatalogBoundKeepsFilesAndReloads()` 记录数量440与1028不符，随后80秒超时。独立重跑 [session日志](../validation/backend-api-development/session-independent-replay.txt) 仍失败并超时。该项没有改成通过。

当前 `test_session.exe` SHA256 为 `d1614cb59d49ade6013f75df24f6d4c245319959d68075732a4d48d648bd3399`，与此前 `ui-readability` 的 [测试可执行文件清单](../validation/ui-readability/receipt.json) 完全相同，本轮没有修改其源码或执行文件。相同哈希说明复用了原二进制，不能证明根因。本轮最终按钮调整后再次运行7个受影响套件，结果见 [最终相关回归](../validation/backend-api-development/final/ctest-affected-driver.txt)。不能据此宣称完整11/11通过。

此前 `ui-readability` 完整回归还曾记录 `SessionTest::finalizedSequenceDenominatorAndSaturation()`、`'session.connected()' returned FALSE.`、`tests/test_session.cpp(473)`；旧记录保留。新增功能首轮保存路径把`{id}`编码成`%7Bid%7D`而失败，修复与成功重跑分别保存在本目录路径检查点；凭据测试曾因按钮名称和漏点“下一步”而失败，中间编译还曾遇到可执行文件正在运行导致Permission denied。原始失败日志均保留，最终构建和执行记录另列。

## 部署与边界

部署目录为 `dist/PortBridge-backend-api-1/`，独立ZIP为 `dist/PortBridge-backend-api-1-windows-x64.zip`。旧 `dist/PortBridge-ui-readability-1/` 和默认 `dist/PortBridge-0.1.0-windows-x64.zip` 保留。部署、ZIP完整性、解压逐文件哈希、仅系统PATH下启动和本地TCP/UDP回环结果见 [包验证](../validation/backend-api-development/package-receipt.json)。

一期不支持YAML、OpenAPI3.2、外部引用自动获取、自动刷新/差异合并、multipart文件、复杂参数序列化、OAuth/OIDC和组合认证的请求转换；必填校验不等于完整JSON Schema验证。物理串口、2.5G饱和、干净Windows安装和任意物理DPI仍未认证。现有HTTP/WS、工作流和原始协议契约沿用原实现。
