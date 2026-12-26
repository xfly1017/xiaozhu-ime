# 专注输入法账号与学习同步服务

## Rime 个人词库（2026-12-15 上线）

GET/PUT /ime/sync/v1/rime-learning 对应独立表 rime_learning，勿与 libime 的 mature_learning 混用。 使用原有 Bearer 会话。GET 返回 revision 和 blob，PUT 提交 expectedRevision 和 blob，冲突返回 409。空文档 revision 为 0。见[密文格式、数据流与回退](../../../docs/rime-shell-plan.md)。发布基于线上源码增量生成，不包含本地未发布的快传接口。

2026-10-29：已部署 GET/PUT `/ime/sync/v1/clipboard`，沿用账号认证；每账号内存保留最新密文两分钟，重启丢失，无新增表或环境变量。接口格式、架构、部署回滚和 11 项测试证据见 [剪贴板同步](../../../docs/clipboard-sync-v1.md)。该消息不是知识文档，不应写入知识包接口。

服务部署在腾讯云 Lighthouse `43.142.18.64` 的独立 `focus-ime-sync` 容器。数据库在 `/home/ubuntu/ime-sync/data`，Caddy 将 `/ime/sync/*` 转发至本机 8768 端口。它不使用 VoiceHub 的账号表或数据卷。`GET https://43.142.18.64/ime/sync/health` 可检查服务。

当前采用单人账号模式。Windows 管理端通过 SSH 在服务器执行 `bootstrap`，账号令牌以 Windows DPAPI 保存；配对码五分钟有效，手机管理页可用内置扫码连接。配对页的领取密钥放在 URL 片段中，不发给 HTTP 服务器。手机会话保存在 Android 应用私有偏好中。华为手机内置相机实扫及首次同步已验证。

每台设备上传 `focus-learning-v1` 格式的完整本地学习快照及单调递增的修订号。服务器分别保留最新设备快照；该协议仅用于原Core保留路径。成熟学习不借用该原Core格式；2026-11-03通过独立mature-learning接口共享，不把旧同步任务正常当成成熟共享通过。本地快照不写入账号汇总，以免重复累计。

2026-10-28：学习词句编码接受 4–64 位九键数字或小写全拼，混合编码不接受。旧服务只接受数字，Windows 上传全拼记录会得到 HTTP 400 并阻断后续知识同步；修复已部署至独立同步容器，10 项服务端测试和客户端同步通过。

Android 启用的自定义知识包及启停状态作为账号范围内的加密文档同步。Android 使用 Keystore 保管密钥，Windows 使用 DPAPI 保管配对密钥；服务器只保存带修订号的密文，不解析知识包原文。Windows 同步程序可下载、解密并生成词条索引，但成熟普通拼音未消费该索引；知识包编辑/启停仍在 Android，双端同时编辑的冲突合并尚未实现。

## 成熟词库接入与数据模型

2026-11-03独立成熟共享接口已部署。GET /ime/sync/v1/mature-learning返回revision/blob；PUT提交expectedRevision/blob，CAS冲突409，客户端最多四次读合并重试。沿用现有Bearer账号认证和配对密钥，AES-GCM域focus-mature-v1，与知识文档分离；服务器不解析学习正文。独立SQLite mature_learning表每账号保存一份revision/密文，不新增环境变量。解密文档上限2MiB，服务端密文请求上限3MiB，合并及删除语义见[协议](../../../docs/mature-learning-sync-v1.md)。

2026-11-08 的 mature-learning 与知识库调度描述适用于旧客户端。2026-12-17 现役 Rime 走独立的 rime-learning 接口。同步文档由客户端加密，个人词的使用强度按较大值合并。旧设备快照保留兼容。关闭同步不删除远端记录。

主要接口：

```text
GET  /ime/sync/health
GET  /ime/sync/v1/learning
PUT  /ime/sync/v1/devices/{deviceId}/learning
GET  /ime/sync/v1/mature-learning
PUT  /ime/sync/v1/mature-learning
GET  /ime/sync/v1/knowledge
PUT  /ime/sync/v1/knowledge
GET  /ime/sync/v1/clipboard
PUT  /ime/sync/v1/clipboard
GET  /ime/sync/v1/transfer/devices
PUT  /ime/sync/v1/transfer/devices/{deviceId}
DELETE /ime/sync/v1/transfer/devices/{deviceId}
POST /ime/sync/v1/pairings
POST /ime/sync/v1/pairings/{pairId}/claim
GET  /ime/sync/v1/pairings/{pairId}
POST /ime/sync/v1/auth/refresh
```

快传设备目录 API 目前仅在本地源码实现并通过单测，尚未部署或接入任何客户端。它只登记账号内的设备类型、名称和公钥，不传文件；现有账号会话仍未绑定具体设备，删除登记也不能独立完成设备撤销。三端文件传输须先补齐设备密钥证明、撤销和局域网直传，具体边界见 `D:/XiaozhuIME/docs/quick-transfer-v1.md`。

## 部署与检查

成熟接口本次部署使用server/deploy_mature_remote.py，部署前保留数据库及旧源码，并保留回滚容器。健康检查不代表端到端同步通过，需使用Windows正式运行库的verify_mature_sync_live.py/verify_mature_synced_recall.py及手机召回验证；不输出完整学习或凭据。

部署脚本位于 `server/deploy_remote.py`、`server/update_remote.py`。服务器环境变量文件只保存在服务器，不提交到仓库。Windows 共用任务每五分钟触发，Rime 阶段单独限频。Android 使用持久化 JobScheduler 和到期补偿。见[客户端调度与验收](../../../docs/rime-shell-plan.md)。

本地检查：

```bat
cd server
python -X utf8 -m unittest test_mature_learning test_ime_sync
```

手机号短信账号模式仍需腾讯云短信配置；当前单人模式不依赖短信。正式分发前还需专用发布签名和账号恢复方式；华为实机扫码已通过。
