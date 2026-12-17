[English](README.md) | **简体中文**

# Apps 宿主测试

这些测试用小型宿主 fake 编译生产代码中的共享导航 helper、Settings 恢复出厂确认页和
Setup Wi-Fi adapter。覆盖 RUN/BACK/OPEN_PAGE 提交、gateway 持有的 ID 副本、准入失败、
恰好一次完成、持久化 reset 请求失败与重试、成功请求去重、Wi-Fi 会话与操作过滤、回调投递
以及可重试的 teardown。应用 UI 宿主测试还覆盖 CJK 正文换行与禁则、单行标签高度约束、
页头动作的追加语义、下拉刷新 attach/resume 保护、toast 替换/自动关闭、IME T9 组合与销毁、
天气预警数据新鲜度、预警级别/状态/类型的中英文 API 值本地化以及设备绑定窗口状态机。

套件还会单独编译每个 App 的硬件无关逻辑模块（本目录 `CMakeLists.txt` 中的每个
`add_apps_host_test` target）：倾角与校准、公历转换，以及计算器输入编辑、求值和显示格式。
新增模块时在该文件中注册；现有列表只是示例，不是注册点。

从仓库根目录运行普通 profile：

```sh
cmake -S layers/apps/tests/host -B /tmp/mt-apps-normal -G Ninja \
    -DAPPS_SANITIZER=none
cmake --build /tmp/mt-apps-normal
ctest --test-dir /tmp/mt-apps-normal --output-on-failure

```

`APPS_SANITIZER=address` 或 `thread` 选择 sanitizer profile；每个 profile 使用独立构建
目录。

这些宿主检查不替代 ESP32-S3 的 UI、射频或内存验证。
