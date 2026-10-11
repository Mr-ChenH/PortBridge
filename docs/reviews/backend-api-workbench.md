# 原生后端接口工作台重构

本轮按用户明确调用的 `/orchestration` 使用真实 Orca 监督代理，将竞品研究落地到 native Qt Widgets。发布标识 `backend-api-workbench-1`；当前源输入 **115**，EXE SHA256 `43e5306e0d5a029e39d0340c10983a547aed6a8ab444c0f5ce193981ba9fe4f5`。

## 最终实现

- HTTP目录使用真正的两级model/tree，分类节点与请求叶节点分离，可折叠、可搜索，单击/Enter按稳定ID载入。搜索和展开不触发业务请求；取消/活动/无效请求载入均恢复实际编辑身份。空folder与字面未分类统一显示，不复制请求。
- 侧栏支持宽度和收起状态持久化。收起宽度来自实际控件minimumSizeHint，恢复入口顶端可达；空态依据筛选后的真实叶计数恢复。项目更多收纳来源/更新/自动检查/项目管理，环境位于工作区上下文。
- 导入接口默认只读文档，自由请求默认调试。真实QStackedWidget切换不重新载入草稿，标题/面包屑/保存状态一致；名称和分类在明确编辑窗口。文档和调试当前模式有清晰的主题选中标记。
- 请求/响应保留分割区域，历史默认收起，响应正文优先。记录按不可变操作和步骤请求ID归属，原环境与当前环境分别展示；旧失败/取消/省略响应显示自己的状态，未保留快照不借用最新Authorization。
- MainWindow统一拥有Ctrl+K，HTTP恢复目录搜索，WS聚焦URL，原始通信聚焦样本。HTTP文档模式的Ctrl+Enter无论外部控件焦点均不发送；显式public triggerSend合同继续有效。原始/WS/序列执行代码保留。
- 紧凑HTTP参数页用真实滚动容器，实鼠标/键盘可编辑path/query并触达增删工具，响应仍可达。树和参数滚动视口的深浅调色在父样式之后显式应用，真实绘制色/文本对比度有验证。
- 导入/更新继续显式读取来源、背景准备、取消/迟到结果和原子提交守卫。高级六组默认keep策略可展开滚动，覆盖影响始终说明。合并窗口采用有界上下文/策略区与独立水平列表/差异，选中方法/路径可见；切策略仍即时更新当前行。
- 只读文档参数表按实际行数限制高度，模型/原始内容按需渲染。安全表单文本示例可确认应用，敏感/遮蔽/结构深度占位和文件行不自动填入；用户选定上传路径保留。

运行Token/Authorization的用户显示开关、复制/预览导出范围与便携保存遮蔽规则继续有效。源码对照未发现parser/store/transport/auth或序列执行器变化；本轮完整多草稿、多并发标签及原OAuth剩余授权类型未纳入完成范围。

## 协调结果与独立审核

Run `run_567504a3704a` 使用本机Orca1.4.224、已配置Pi启动器，模型沿用用户配置。最初Codex未启用的预检查失败保留，无残余编辑任务。A目录、B工作区、C导入/更新/文档分别拥有文件；中央构建和交付由协调端独占。审核发现按原文件边界分派修正，而不是让审核代理修改产品。

详细Task/Dispatch、worker_done、释放/复用回执与实现报告位于 [协调证据](../validation/backend-api-workbench/orchestration/)，总体范围见 [重构计划](../project-factory/32-backend-api-workbench-refactor.md)。先前两次独立审核阻塞、第三次R1–R12关闭但R13待修的事实及图像保留；最终独立复验已关闭R1–R13，当前0 P1 / 0 P2 / 0 P3，无本轮范围内阻塞。实际原生图像的深/浅说明文字对比度分别为14.46:1与13.20:1。报告见 [独立审核](backend-api-workbench-independent-review.md)。

## 最终验证

- **完整CTest13/13通过**，162.73秒；HTTP/WS调试47通过/0失败/1图集条件跳过，项目50通过/0失败/4图集条件跳过，后端37通过/0失败/2条件跳过。相关图集、框架项另行有实际执行证据。
- 原生Windows100%/125%/150%软件缩放，导入更新/操作守卫/文件示例/旧记录/真实快捷键/参数鼠标编辑/高级策略/深浅主题与紧凑布局均通过。每档后端23项通过；专门目录15项覆盖native/Fusion绘制和512/2000节点。
- **115源输入与最终EXE在完整验证期间保持不变**；独立真FastAPI仅在显式发送后出现一次 `GET /api/users/42 → 200`，定义请求单独记录。
- 两千操作、5,554,794字节、512导入/更新请求的UI心跳标准保持1200ms；观察值如下，不代表任意机器/负载保证。

| 环境/软件缩放 | 导入最大停顿 | 更新最大停顿 |
| --- | --- | --- |
| offscreen | 200ms | 249ms |
| 1 | 253ms | 290ms |
| 1.25 | 279ms | 359ms |
| 1.5 | 310ms | 301ms |

[冻结回执](../validation/backend-api-workbench/final/result.json) · [FastAPI记录](../validation/backend-api-workbench/framework-fastapi/result.json) · [真实原生图集](../validation/backend-api-workbench/gallery.html)。

## 历史失败与实际证据边界

保留build-01共享样式引号失败、build-02真实moc声明接入失败、早期焦点/空路径行截图夹具失败、无效继承层级导致的final-01失败，以及独立审核的R1–R13前后证据。构建/测试前后原有未提交改动均保留，不commit/push/外部发布。早期native根目录探查重跑使用相同路径，其失败原因保存在对应任务报告与独立截图快照；后续native-visual-02与final-01/02/03使用独立路径，原有发行验证未覆盖。

截图以真实native QWidget抓取为准；带native-panel-on-mainwindow-composite字样的是独立原生面板像素叠加主窗口背景，另存原面板，不能当作一次OS屏幕截图。150%日志记录了屏幕约束与实际逻辑客户区；该验证不证明工作区低于1024×768时整个OS窗口/页脚都可见，也不证明任意物理DPI/显示器、全新Windows、真实串口硬件或饱和负载。

独立包验证已完成：ZIP完整性与解压后8291个文件哈希匹配，另校验manifest；8个部署深浅页面与4个解压页面启动成功，环境为Windows系统PATH、移除Qt变量。TCP/UDP各完成并收到500帧，零缺失/校验错误。当前实际存在的5542个历史发布文件哈希不变，打包前已缺失的路径如实列在回执中。

发布包：`dist/PortBridge-backend-api-workbench-1-windows-x64.zip`，418657781字节；SHA256 `66ebd3ca66168e314cec1e7cd8258c56500af1943f96c6636e0361a877587439`。EXE SHA256 `43e5306e0d5a029e39d0340c10983a547aed6a8ab444c0f5ce193981ba9fe4f5`。回执见 [package-receipt.json](../validation/backend-api-workbench/package-receipt.json)。首次包驱动在历史audit-fix目录缺失时提前失败，没有生成包；`package-failure-01.json`和`package-driver-01.txt`保留，修正为保护实际存在文件后通过。

21个Orca工作任务当前均completed，0个reclaimable代理资源；历史失败Dispatch和运行时因user_takeover保留的终端决定均有回执。协调结果见 [tasks-final.json](../validation/backend-api-workbench/orchestration/tasks-final.json)、[workers-final.json](../validation/backend-api-workbench/orchestration/workers-final.json) 与 [reclaimable-final.json](../validation/backend-api-workbench/orchestration/reclaimable-final.json)。压缩包内文档是生成时快照，最终交付回执和本段生成后追加到工作区，已验证ZIP未重写。
