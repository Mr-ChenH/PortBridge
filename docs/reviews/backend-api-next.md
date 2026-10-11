# 后端接口后续开发：YAML、合并与显式刷新

本轮完成 [后续开发计划](../project-factory/28-backend-api-next-phase.md) 中的 YAML 来源、合并当前项目和显式刷新差异，交付修订 `backend-api-2`。一期的新项目导入保留；后续的OpenAPI3.2、受控外部引用、OAuth登录和multipart文件仍为明确未支持范围。

## 行为与实现

| 模块 | 改动 |
| --- | --- |
| `openapi_yaml.*`、`cmake/OpenApiDependencies.cmake` | 固定yaml-cpp0.8.0提交和源包SHA256，以事件解析构建有界JSON树，拒绝别名/合并键/重复键/自定义标签/多文档/非有限数 |
| `openapi_document.*`、`backend_api_discovery.*` | JSON/YAML共用OpenAPI映射，文件保存来源身份；跨分组相对server按每个接口自身来源解析，避免错误目标 |
| `backend_api_merge.*` | 按来源+方法+路径规划新增、说明更新、无变更、本地保留；相同本地接口多个副本拒绝猜测匹配 |
| `http_project_store.*` | 检查project/environment/revision，容量校验后一次事务提交；保留环境、认证、变量和运行值 |
| `backend_api_merge_dialog.*` | 原生逐项差异和变更字段，保留原/新说明，取消及确认期间上下文/活动变化不提交 |
| `backend_api_import_dialog.*`、`protocol_debug_page.*` | 第三步选择新项目/当前项目，HTTP侧栏显式刷新已记录来源，处理未保存草稿，确认后刷新当前请求说明 |
| `scripts/deploy.ps1`、`THIRD_PARTY_NOTICES.md` | 发布yaml-cpp MIT许可证，静态链接不增加运行时DLL |

已有请求只替换 `documentation`，ID、名称、分类、方法/URL、路径参数、query/header、Body、业务认证、断言和提取保持本地值；未选或未返回的请求不删除。用户随后显式应用示例时，路径示例读取更新后的说明，不使用旧提示值。新增请求进入当前项目，基址使用当前环境或经用户确认的完整server。来源更换或匹配歧义不会静默覆盖。窗口不后台轮询，不复用上次文档凭据；明确获取只访问定义，业务调用仍需显式发送。

操作和边界见 [刷新/合并指南](../backend-api-refresh-guide.md)。

## 测试证据

[最终回归清单](../validation/backend-api-next/final/result.json) 冻结121个源码输入，保存程序和11个测试可执行文件哈希，并在验证后检查源码未变。

- `backend_api`：17通过、0失败、1跳过（含初始化/清理）；需要外部地址的框架项默认跳过，随后分别在真实FastAPI和Springdoc服务上单独通过。
- YAML测试覆盖类型保持、敏感示例清除、版本映射、重复键/别名/合并键/标签/多文档/非有限数/深度/UTF-8拒绝，以及在线读取→导入→真实业务GET。
- 合并测试覆盖更新与新增、重复导入不增加副本、缺失接口保留、匹配副本冲突、旧revision拒绝、文件夹容量失败不部分提交、重新加载，以及本地执行字段和环境运行值保留。
- 原生取消和确认期间项目变化测试保持原请求；主窗口显式刷新测试保留项目/请求ID，只有定义GET，无自动业务调用。
- 深浅主题与Qt软件100%、125%、150%各执行刷新和一期导入流程，生成每档14张截图；每档4通过、0失败。变更字段、底部确认/取消及主窗口说明已查看，正式截图见 [图集](../validation/backend-api-next/gallery.html)。
- 完整CTest：11/11通过。原始网络、session、ui、workflow、workflow_ui、workflow_protocol、workflow_integration、workflow_e2e、protocol_debug、http_projects、backend_api均退出0。[完整日志](../validation/backend-api-next/final/ctest-all-driver.txt) 与最终清单对应。

真实框架继续验证FastAPI0.140.13/Uvicorn0.51.0的`/openapi.json`，以及Spring Boot3.4.5/Springdoc2.8.8/Knife4j4.5.0的分组目录和定义。只有原生测试明确发送时调用`/api/users/42`，得到200与id=42。[FastAPI访问记录](../validation/backend-api-next/framework-fastapi/wire-receipts.json) 和 [Spring日志](../validation/backend-api-next/framework-springdoc/server-log.txt) 保留所有验证运行；当前YAML路径使用受控本地HTTP定义服务，未宣称每个框架都实测了YAML端点。

## session失败处理与证据边界

一期完整回归及独立重跑的记录数量断言/80秒超时保留在 [一期失败记录](../validation/backend-api-development/before-footer-width-fix/ctest-all-driver.txt) 和 [独立失败记录](../validation/backend-api-development/session-independent-replay.txt)，没有改写为通过。

本轮单独执行1028个持久化采集文件的检查，[诊断日志](../validation/backend-api-next/session-catalog-diagnostic.txt) 为3通过、0失败，约4.1秒；随后完整session套件 [独立复跑](../validation/backend-api-next/session-full-diagnostic.txt) 32.6秒通过。此前失败的确切根因仍未确认；没有据此修改采集协议或放宽1028记录/文件及1024目录容量断言。

测试只增加了密集文件持久化等待预算（15秒→60秒），session执行包装器80秒→180秒、CTest外层190秒；其他测试包装器沿用80秒。该预算为慢Windows存储留出排空时间，保持失败超时有界。生产代码中的采集队列、完整性发布和退出预算不变。之前 `SessionTest::finalizedSequenceDenominatorAndSaturation()`、`'session.connected()' returned FALSE.`、`tests/test_session.cpp(473)` 的历史失败仍保留。

第一轮完整11/11通过后复核出跨服务分组的相对server来源问题，已按接口来源修正，补充第二服务来源的解析测试并重新执行最终回归；修正前证据保存在 `before-source-server-fix/`。随后补充刷新后显式应用路径示例的检查，修正旧路径提示值会被再次应用的问题，修正前证据保存在 `before-refreshed-example-fix/`，最终日志对应再次冻结后的版本。配置/编译中的中间失败也保留在本目录，最终构建日志另列。

## 部署

交付 `dist/PortBridge-backend-api-2/PortBridge.exe` 和独立 `dist/PortBridge-backend-api-2-windows-x64.zip`。旧backend-api-1目录及ZIP、ui-readability目录和原默认ZIP保持保留。[包验证](../validation/backend-api-next/package-receipt.json) 记录ZIP完整性、逐文件解压哈希、构建程序一致性、仅系统PATH下启动及本地UDP/TCP各500帧回环。

软件缩放测试不等于任意物理DPI认证；物理串口、2.5G饱和和干净Windows仍没有实测。本轮没有提交或推送，工作区保留全部代码、设计和验证材料。
