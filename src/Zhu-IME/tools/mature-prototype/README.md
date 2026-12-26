# 统一内核隔离测试版 0.2

独立包名`co.heyin.focusime.prototype`，桌面名称“统一内核试写”；新增可选择的“统一内核测试输入法”，与现役专注输入法并存。无网络权限，不迁移或覆盖现役数据。

打开App可试写九键和全拼，或进入“跨应用测试”。若要手动试键盘，点击“启用测试键盘”，在系统设置启用后从选择器选择“统一内核测试输入法”。测试完成可切回“专注输入法”。不要把测试布局作为最终产品设计。

测试键盘支持九键、候选选择、独立音节确认行、删除优先撤销、上屏/重试、清空组合及学习开关。候选隐藏原码和纠错标记，最多六组后接单字；触摸期间暂存刷新。试写页与测试IME分别使用learning、ime-learning目录，尚未实现两个会话的快照合并，不把同内核写成学习已同步。

普通可核对输入框的学习确认使用提交后的有界文字回读与组合结束通知；单靠commitText返回true只能说明调用发出。回读不可用时保留未确认状态且不学习，可清空组合退出；密码、未知scope或禁止学习的输入框不回读、不学习。禁止学习scope只按调用结果结束本地组合，不宣称已验证宿主实际写入。

自带测试输入框在单独进程中，可模拟拒绝提交和禁止个性化学习。按需布局读取仅在debug包且宿主为本测试包时生效，不向第三方宿主开放正文读取，不写诊断正文日志。华为密码框没有暴露本测试IME，不能算密码场景实机通过；另有权限规则单测。

华为已安装arm64 debug包。构建来源和脚本维护在相邻Core工程：

```text
python D:/XiaozhuIME/src/FocusInput-Core/tools/build_android_mature_deps.py
python D:/XiaozhuIME/src/FocusInput-Core/tools/prepare_mature_ninekey.py
python D:/XiaozhuIME/src/FocusInput-Core/tools/configure_android_mature.py
python D:/XiaozhuIME/src/FocusInput-Core/tools/package_android_mature_prototype.py
python D:/XiaozhuIME/src/FocusInput-Core/tools/test_mature_phonetics.py
python D:/XiaozhuIME/src/FocusInput-Core/tools/test_mature_segment_learning.py
python D:/XiaozhuIME/src/FocusInput-Core/tools/verify_android_mature_ime.py
```

依赖本机已固定工具链和源码，不是干净环境一键构建。APK在本目录`app/build/outputs/apk/debug/app-debug.apk`；签名仅供本机测试。

已验证结果见`D:/XiaozhuIME/src/FocusInput-Core/docs/mature-ninekey-prototype.md`。设备脚本仅操作自带测试输入框，结束时恢复之前默认输入法。尚未验收微信等真实应用、厂商安全输入、读回不可用宿主、长时稳定性、严格端到端性能、触摸压力及多种生命周期中断。旧Core学习未迁入，账号同步和跨进程合并未接入。

本轮首次UI保存曾报“Home is not set”，已在隔离Android桥接改为应用路径原子保存并复验；不得通过设置全局home环境来掩盖沙箱问题。资产模型目前固定，升级模型时还需增加私有缓存版本校验。
