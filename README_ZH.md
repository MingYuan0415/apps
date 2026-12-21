[English](README.md) | **简体中文**

# MicroTech Built-in Apps

本仓库提供 MicroTech 固件随镜像发布的 LVGL 内置应用。每个挂载页面拥有独立 Screen，各应用通过 App Manager 生命周期管理 UI 和前台会话，通过中间件服务读取状态或发起操作，不直接拥有硬件驱动。

## 目录结构与应用

- `common/`：面向 368 x 448 S3 AMOLED 与 320 x 480 P4 IPS 两个目标的共享页面骨架（64 px 标题栏，36 px 标题）、圆形图标底的导航/命令行、值行和语义状态，保留异步导航 API；分组列表（`app_ui_group_*`，行间 1 px 分隔）、胶囊按钮（`app_ui_button_set_kind` 主要/次要/危险）、分段控件（`app_ui_chip_*`）、状态胶囊（`app_ui_add_pill`）、页内模态底部面板（`app_ui_sheet_*`）、自动关闭的瞬时 toast（`app_ui_toast_show`）与共享 SVG 图标集（`assets/ui_*.svg`，经 `app_ui_image`/`app_ui_icon_set_color` 及行/动作/分组行的 `image_id` 变体使用）。尺寸与间距常量（4 px 网格、圆角 12/20/全圆、触控高度）位于 `app_ui_theme.h`。`app_ui_ime` 提供页面级底部输入法：中文使用 4,011 字 MIT 100ask 字典并由 app 自有 T9 状态机解析，英文/数字/符号采用手机式布局，支持九键中文和密码/文本输入；英文键盘包含数字行、三行字母和底部标点/空格/完成行，符号页为可滚动长页并带独立退格键，覆盖常用标点、数学与货币符号；语言切换放在手机输入法的左下角语言键位置；中文九键键盘为手机式布局，左侧栏在空闲时显示标点、有拼音歧义时显示拼音备选，主键区字母键上方显示 T9 数字，长按输入对应数字，底部行为符号、语言、光标、空格和完成键；组合栏只显示当前拼音，不显示 T9 数字序列；中文候选会合并同一 T9 序列下所有合法拼音的候选，使用六格候选栏和可展开的三行候选格，候选翻页/展开不会重建键盘。键盘与候选栏保持页面全宽，app-manager 的可穿透边缘返回门控只接管真实向内手势，因此边缘功能键的点击仍按普通按键处理；键盘作为页面 Flex 子节点显示时压缩内容，样式由组件自持（app_theme 的默认主题已排除 textarea/keyboard）。
- `home_app/`：表盘用 60 格秒环动画走到当前秒，整分时排空清零；天气摘要或预警需要更多空间时，秒环移到时分右侧。顶部行位于控制中心下拉带下方，左右留出更宽边距，显示日期和电量。产品包含日历和时钟时，点日期可打开日历，点表盘可打开时钟。点天气摘要查看实况和地点详情，有逐小时数据时可点「逐小时」直接查看预报。缓存或过期实况标明状态和已知时间，生效预警可单独点入列表。计时保留在控制中心。底部不再固定按钮：在表盘左滑打开最多四项、每行两项的常用面板，在常用面板右滑返回表盘，底部两个圆点标示当前页。点「编辑常用」进入勾选列表，清空后可点「添加常用应用」。常用应用按 `launcher_order` 排列，默认不含天气。HOME 键在表盘打开完整应用目录，在两个子页均返回表盘。
- `menu_app/`：由 App 注册表驱动并按 `launcher_order` 排序的应用索引。每个可见 App
  使用统一的双行导航项，展示图标、名称、启动器摘要和进入指示；新增 App 只会延长
  可滚动列表，不引入固定重点位或逐 App 的布局分支。
- `clock_app/`：时钟枢纽页改为填满首屏的时间仪表盘：秒级数字时钟、星期与校时来源胶囊、
当日进度轨道，以及带实时圆环摘要的倒计时、秒表、专注三行。倒计时圆环内显示运行状态，
环下给出预计结束时间、预设或自定义时长及开始/暂停/重置；秒表采用稳定数字区、分钟轨道，
并记录最近与最快分段；专注显示工作/休息阶段、轮次与阶段进度，支持三组工作/休息预设；
自定义时长把时/分滚轮与四个常用时长放在同一张卡内。每次计时状态切换仅触发一次 120 ms
透明度脉冲，不使用常驻循环动画；运行中切换预设等瞬时冲突使用共享的自动关闭 toast，不移动页面控件。
- `recorder_app/`：双声道录音主页、播放库与录音详情三页。主页把「开始/停止」圆钮与「暂停/继续」
放在同一条固定高度的控制带里（暂停槽位常驻，仅按钮本身显隐），录音结束显示「已保存 m:ss」回执，
命令被拒时状态行给出原因（剩余空间不足、存储卡或音频不可用、读写失败），到达 30 分钟上限的
自动停止回执为「已保存 m:ss · 达到上限」；服务进入 ERROR 不锁死圆钮，下一次点击即可重试，
容量与 30 分钟上限合并在
一行元信息中，缺卡时显示「存储卡未挂载」而不是 0 MB。主页只读索引计数，索引过期（卡在应用外被写入
或删除）时主动请求重发布，不会停留在上一张卡的计数。播放库每行是「本地录制时间 + 时长 + 箭头」，
点击直接进入详情页（时长、大小、录制时间、播放进度、播放/停止与删除）；删除在详情页二次确认，
成功后返回列表。索引代次或内容修订不符时列表拒绝跳转、详情页隐藏播放与删除并提示「内容已变化」。
列表长按任意一行进入多选：行尾箭头换成勾选标记，底部出现「取消 / 全选 / 删除 N」操作栏，
点行或长按切换选中，选空即退出；删除经一次确认后逐条提交，全部完成后回执「已删除 N 个录音」，
任一条失败则中止并显示原因。多选期间列表冻结为进入时的行，服务每次删除后重新发布索引不会刷新
行或丢失滚动位置，批次结束后统一重建。
录制、播放、删除与 `.part` finalize 全部经由 `recorder_service` worker，页面只提交命令并轮询
generation 快照；库行直接提交行操作。
- `calendar_app/`：公历月历页，只读取 `time_service` 本地时间与质量；提供上月/下月/今天导航、7 列日期网格与选中日期信息（星期、ISO 周号、年内第几天）。今日用 accent tint、选中日用 accent 描边区分；跨日由自有 1 s 定时器跟随，网格按显示月份重建，页面单屏不滚动。
- `calculator_app/`：单页四则运算计算器，静态页面（无 timer/订阅）与固定 5 x 4 键区；表达式行与结果行各自单行右对齐，引擎为纯逻辑模块 `calculator_math`，支持小数点、±、百分号、退格，按运算顺序从左到右求值，除零与溢出进入错误态并由 `C` 或数字键复位。计算过程只存在于页面内存，重新进入应用从 0 开始。
- `level_app/`：IMU 气泡水平仪；校准偏移经 `chore_service` 短任务读写并跨挂载保留，
恢复出厂后重载为零。
- `files_app/`：存储卡分页浏览与详情。文件行按完整名称换行并由内容决定高度；目录点击进入，非根目录的「当前目录详情」支持显式删除空目录。每批 16 项，上一批通过有界重枚举恢复；目录、批次位置和版本化选择在 App 生命周期内保留，从详情返回或屏幕重挂载后恢复。页面使用独立堆缓冲接收结果副本，选择和删除绑定相对路径、挂载代次、内容修订号；读取/翻页期间旧行不可选择。详情展示完整路径、类型、大小与实际修改时间，删除二次确认且不递归；忙、过期、目录非空、权限、路径超限和介质故障分开提示。
  新列表请求立即使已显示批次失效，旧行由 poll timer 在点击回调结束后清除；提交拒绝和异步失败也不保留旧目录内容。无卡提示前往存储管理重新挂载，忙碌与介质故障分别提示。设备状态页将 READY/BUSY 均视为已挂载，BUSY 保持警示色。
- `notes_app/`：备忘录与待办清单，含 `root` 与 `editor` 两页。每条记录经
  `app_storage` 独立存于注入的数据根目录；内存最多保留 64 条 1 至 2048 字节
  UTF-8 记录，flags 规范化为 `TODO`、`DONE`、`PINNED`，纯空白文本会被拒绝。
  排序为置顶优先，其后依次是未置顶的未完成待办、普通笔记、已完成待办，同组内较新
  ID 在前。加载与存储失败显示独立的加载/错误状态并可重试；IO 错误按加载失败处理，
  不误报为损坏文件。编辑文本在 600 ms 空闲后自动保存，页面 PAUSE 时同步冲刷，加载、
  保存或删除失败时保留页面并提供重试/放弃；空草稿不建文件，清空已有记录在离开时
  弹出删除确认，屏幕暂停则保留记录。列表支持完成切换、置顶与类型转换、确认删除，
  以及确认后成批清理已完成待办且单条失败继续处理。损坏文件只计数并保留。详见
  [`notes_app/README_ZH.md`](notes_app/README_ZH.md)。
- `diagnostics_app/`：硬件自检页，由设置页五次点击入口打开，`HIDDEN` 标志使其不出现在普通应用目录。
- `settings_app/`：首页固定一屏，点击亮度或音量读数进入「显示与电源」或「声音」。中间四行依次为 Wi-Fi、蓝牙、「按键设置」和显示电量的「设备状态」，底部提供「关于与维护」和已安装的「连接向导」。「按键设置」由两页组成：选择「主页键」或「电源键」，再在动作选择器中为「单击」「双击」「长按」分别选择「无操作」「系统主页」「返回上一级」「控制中心」「最近任务」「开关屏幕」「亮度 ±」「音量 ±」「切换静音」；不支持的音频动作置灰并给出说明，当前值标记「已选」，选择后经 App Manager 立即保存并持久化到 NVS，「恢复默认」经二次确认后恢复默认绑定。设备状态页可进入存储管理和时间设置；时间页显示校时来源，可直接前往 Wi-Fi 联网校时。
  提供自动熄屏和设备支持的待机延迟选项、电源详情、连接管理、运行时固件信息、独立存储页（挂载状态、总量/剩余量、当前操作、重新挂载、刷新容量、安全卸载、二次确认的格式化与格式化恢复，占用时提示并拒绝破坏性操作）及恢复出厂设置确认页。
  声音页拖动经 `audio_service_set_volume()` 即时应用且不写 flash，松手或按键微调音量（步长为 5 个百分点）后经 `audio_service_set_volume_persisted()` 排队提交一次。扬声器静音保留音量；无音频通路时禁用控件并显示「--」。忘记网络与解绑在页内底部面板中二次确认；恢复请求只有在 reset journal 持久化成功后才进入不可重复点击的重启等待状态；保存失败时页面保留并允许重试。Wi-Fi 页还会为未保存的扫描行或「手动添加网络」打开本机凭据页：SSID/密码经 `app_ui_ime` 输入，按 connectivity-manager 的 SSID/密码策略校验后通过 `connectivity_manager_request_connect()` 提交。设置与向导共用 `common/` 中的凭据页。
  Wi-Fi 页将当前 IPv4 链路、附近网络及其他已保存网络按 SSID 和安全类型去重展示。
  已保存网络可直接连接、修改个人网络密码或确认删除。清除全部网络单独确认。
  Wi-Fi 页和凭据页区分凭据未保存、默认网络未更新和开关设置未保存。
  网络列表持续显示凭据未保存的提示，直至保存匹配凭据或链路断开。
  页面区分重试与自动关闭倒计时。扫描失败时，保留的网络列表标为上次结果。
  开关、连接或删除、扫描的界面等待上限分别为 15、30、40 秒。
  凭据页只在前台订阅事件，按操作 ID 匹配终态，每 500 毫秒轮询兜底。
  无法订阅结果时不发起新连接。连接和取消期间锁定表单，仍可返回；网络列表已满时提示在设置中删除旧网络。
  更换目标时立即清除旧密码。若取消请求因队列已满而未被受理，凭据页通过定时器重试，
  等到取消请求获受理或旧操作到达终态后才允许发起新连接。
- 蓝牙页的「配对手机」和向导的「手机配网」异步开启蓝牙，就绪后开一次配对窗口。
  离开时取消待执行动作或关闭本页开启的窗口，保留蓝牙开启状态。浏览普通设置页保持开关原值。
  确认绑定前需核对两端显示的六位数字。
- 首页和天气页优先显示城市与区县，缺失时依次使用可用地名、地区或「当前位置」。
  上次手机位置的实况标注「上次」，不提供该地点的预报和预警。
- `setup_app/`：`HIDDEN` 首次使用向导。「手机配网」为未绑定设备开启 120 秒 BLE 配对窗口，
  配对期间保持亮屏；已绑定的手机可直接发送 Wi-Fi 配置。「在设备上配网」支持扫描附近网络和手动输入 SSID，无需手机。
  页面只接收本次请求的扫描结果，重扫失败时会标明显示的是上次结果。仅绑定或保存配置不算完成。
  手机再次发起 CONNECT 可确认同一网络。若回落到其他网络，可重试目标网络，或返回后选择「使用当前网络」。
  重新打开向导时，已有连接按当前网络处理，不重复提示回落。无线启动失败可重新扫描，Wi-Fi 服务不可用则提示重启设备。
  所选网络取得 IPv4 且凭据已保存后，点击「进入主页」记录完成；
  「稍后设置」记录推迟。两者下次开机都不再自动进入向导。保存失败可重试或选「仅本次进入主页」。
  从设置打开「连接向导」时返回设置，不替换为主页。开关、断开、忘记网络仍由设置管理。
  外部操作终态触发重读当前网络快照。只有匹配操作 ID 才能结束本地请求，迟到的结果不会覆盖更新的链路状态。
- `weather_app/`：点击实况、接下来四个可用时段或一周温度范围，直接打开对应预报；逐小时预览标出所示时段的最高降水概率。可左右滑动或点标签切换，逐小时曲线最多展示 24 个读数，七天温度条共用一套温标。 预警详情先展示有效时段和防护建议，再展示说明。预警级别、状态和类型兼容 API 英文与中文本地化值，已知英文映射为中文，非 ASCII 中文值原样透传不误映射。根页显示实况更新时间，缓存、过期或沿用位置的读数使用警告色；预报和预警页标注缓存、过期和截断数据。支持下拉或点击刷新，离线且无实况时可直达 Wi-Fi 设置。读取 `weather_service` 快照和 `time_service` 本地时间，不执行网络、JSON 或缓存 I/O。
- `music_app/`：QQ 音乐在线播放器，含八个路由：作为代码根页面的启动检查页、播放器交互首页、侧边栏、歌单、播放列表、歌词、登录方式选择与二维码登录。启动页检查服务和登录状态后进入播放器或登录流程，等待期间可关闭。音乐应用声明 `APP_MANAGER_APP_FLAG_TRANSIENT_ROOT`，从控制中心卡片冷启动时只打开播放页。登录方式页和二维码页为临时路由，扫码期间可返回选择登录方式。应用在启动或登录期间退到后台时，从卡片进入播放器会在同一次导航中移除这些入口页，手势返回可直接回到上一个应用。
  未播放时可打开“全部歌单”，曲库中有对应歌单时也可直达“每日推荐”和“我喜欢的音乐”。播放时点封面或标题查看完整歌曲信息，点三行歌词预览打开歌词页。播放器显示队列位置、只读进度、播放控制与当前模式，支持调节音量、重试可恢复的播放错误，停止并清空队列前需要确认。
  侧边栏为长滚动页，顶部显示当前登录账号的头像与昵称，包含个性电台、每日推荐、喜欢、自建歌单、可用时的收藏歌单与二次确认退出登录；歌单页按每页 10 首分页，列表顶部提供上一页、底部提供下一页，动态预取当前页及前后两页，切页后自动回到列表顶部；播放列表页实时展示当前队列与数量摘要，支持切歌和二次确认删除。歌词页复用七行控件，自动跟随当前句，长句可换行滚动。翻页或滚动时暂停跟随，不中断播放；点“回到当前”或切歌恢复跟随。
  登录拆为渠道选择页与独立不可滚动的二维码页，二维码居中，保留固定渠道身份，过期时在二维码中央叠加刷新入口，服务失败时可重试；已加载凭证先显示“正在验证登录状态”，凭证保存失败与真正过期分开提示。确认登录过期后，App 进入登录方式页，并通过单一、串行、可重试的清理序列移除旧音乐页面，返回时不会重新显示旧账号内容；过期会话再次进入二维码页会在首次进入时立即请求二维码。App 只消费 `music_service` 快照，不执行网络、JSON、图片解码或音频 I/O；登录、播放与队列状态由 middleware 服务持有，播放器音量经 `audio_service` 应用。`music_service` 从单个歌单构建有界队列，发布队列快照并支持切歌/删除；收藏歌单来自账号曲库，`collected_ok=false` 时整个收藏 section 隐藏。seek、已缓冲区间与下载仍未提供。
- `flybirds_app/`：点按场地或选择“起飞”，穿过准备画面里的第一道关口。`flybirds_game` 将首道关口居中，相邻关口高度差不超过 64 px，前 20 分内从 80 px/s 逐步提速至 120 px/s。重开时继续生成新路线。顶栏在准备时显示最高分，飞行时显示本局分数。结算显示新纪录或碰撞原因。起飞前、暂停和结算时均可调整音乐与音效。游戏按前台实际经过的时间推进，扣除暂停时间，单次更新最多计算 100 ms。
  `flybirds_synth` 在 16 kHz 立体声上合成 8 小节芯片音乐与四种音效，`flybirds_audio` 以单写者任务混音后写入 `audio_service`；音频任务不调用 LVGL，先取得独占 PLAYBACK 租约，外部占用时保持静默并在前台每 2 s 重试，不与其他写者争用 DMA；最高分与音乐/音效开关存于 `flybirds_pref` 版本化 Blob，恢复出厂清除。
  writer 的完成信号先于 synth/PCM 复用；关闭或租约释放失败保留句柄，后续 open/close 重试。页面 PAUSE 只有音频关闭成功后才暂停 tick，失败导航仍可继续游戏；重开时本局分数立即归零。无音乐且无活跃音效时按 sequencer 边界批量推进相位并输出零 PCM，静音不改变节拍、租约或供给周期；无效偏好 Blob 尺寸使用默认值，实际存储错误继续上报。
- `tests/host/`：共用导航、天气图标映射表、恢复出厂确认页、Setup Wi-Fi adapter、Wi-Fi 凭据校验/连接流程、apps 持久化，以及各 App 纯逻辑模块（`*_math`）的宿主测试及最小依赖 fake；测试目标清单以该目录 `CMakeLists.txt` 的 `add_apps_host_test` 为准。

每个 App 的只读资源必须放在自己的 `assets/` 目录，并在该 App 的
`resource_manifest.cmake` 中逐条声明；禁止递归 glob。图片资源以 SVG 为唯一入库源
（不提交 PNG）：构建期由 `cmake/mt_app_resources.cmake` 统一执行
`tools/asset_pipeline/svg2png.py`（PyMuPDF）栅格化为 RGBA PNG，再经锁定的
LVGLImage.py 转 RGB565A8 BIN 打包进唯一的 `res` 分区；manifest 记录的宽/高即导出
尺寸，同一 SVG 可登记多条尺寸记录，kind 取值 `SVG|PNG|FONT`。SVG 必须写入终色
（不允许 `currentColor`）并带 `viewBox`。运行时通过 `app_image_ids.h` 中的语义 ID
查询，App descriptor 的 `icon_id` 指向同一资源表，缺失时由系统界面回退到 LVGL
symbol；新增资源需要同时更新 manifest、语义 ID 和 `tests/resources`，改动 manifest
后执行 `idf.py reconfigure`。天气状况图标为 QWeather Icons（MIT）的 `N-fill.svg`
vendor 源，随附 `weather_app/assets/qweather-icons-LICENSE.txt`。

普通 `lv_image` 按原尺寸绘制、在对象框内居中裁剪；未调用 `lv_image_set_scale` 时不缩放，
因此**图标的图形必须落在消费者实际绘制的窗口内**：App 图标以 64 单位设计框绘制、按 72 px
导出，主页常用面板复用的启动器图标格给 72 px、常用勾选列表给 52 px、任务切换器给 56 px；
全部图形须落在设计框居中的 `x,y = 13..50`。
`tests/resources/test_icon_fit.py` 按语义 ID 记录每个绘制窗口并校验墨迹框，
新增或改动图标必须让它保持通过。

共享 UI 图标集位于 `common/assets/`，由 `common/resource_manifest.cmake` 登记到
`APP_IMAGE_UI_*` 语义段，以中性 INK 终色入库，运行时经
`lv_obj_set_style_image_recolor` 着色；`app_ui_image()` 在图片缺失时回退 LVGL symbol。
Setup 连接成功时使用共享的勾选图标。页头动作
按钮（`app_ui_page_set_action`）为 42 x 42 圆形且右下对齐，位于系统控制中心顶部下拉捕获带
（屏幕顶部 52 px，左右各留 76 px 给页头控件）之下，因此页头内容不得占用该顶部区域。
每次调用 `app_ui_page_set_action()` 都会在同一锚点再添加一个按钮；需要在多个动作间切换的
页面保存返回的句柄并切换可见性。

下拉刷新在 MOUNT 由 `app_ui_pull_refresh_attach()` 配置，在 RESUME 由
`app_ui_pull_refresh_resume()` 启用：在页顶放置一条静止时隐藏的提示条，
在 `content`（以及可点击的 root）上向下拖动时整页（页头 + 内容）随位移下移并露出提示条，
达阈值（约 25 px / 56 px）松手触发页面刷新回调并保持「正在刷新…」，页面经
`app_ui_pull_refresh_set_refreshing(false)`（或 8 s 兜底）回弹。天气根页复用
`weather_service_request_refresh()`，设置 Wi-Fi 页复用扫描请求；拖动起点落在可点击行上时
交给行/滚动，不触发下拉。页面在 PAUSE 调用 `app_ui_pull_refresh_pause()`，在 RESUME
调用 `app_ui_pull_refresh_resume()`，成功 PAUSE 后不得保留手势 handler 或兜底 timer。
`app_ui_page_create_home()` 没有独立 content 层（root == content），因此下拉刷新忽略该
页面，attach 后状态保持清零且未挂载。控制中心顶部 52 px 下拉仍归控制中心。

文本框配置末尾的 `multiline` 字段为 false 时保持默认单行 60 px 输入框，为 true 时由调用方设置多行尺寸。`app_ui_ime_commit()` 提交当前候选组合，提交失败时返回 false 且不收起键盘。IME 必须在 `app_ui_page_destroy()` 之前调用 `app_ui_ime_destroy()`：它先从绑定的
textarea 与页面内容移除回调，再删除键盘宿主和浮动候选网格。

每个应用以普通 `const` Page definition 描述 typed ops 及私有内存大小，并在 App 私有 route 表中显式绑定 `page_id`、definition 和 route `user_data`。App descriptor（`APP_MANAGER_APP_EXPORT`、其 `APP_MANAGER_APP_EXPORT_META` 变体，以及 App 还需要控制中心卡片时使用的 `APP_MANAGER_APP_EXPORT_META_CARD`）进入 `.app_manager_apps` 链接段；`apps` 组件使用 `WHOLE_ARCHIVE`，App Manager 的链接脚本负责保留和发现该段。控制卡片 provider 归 App 所有：它只在控制中心传入的宿主下挂载，以服务快照实现 `is_active`，并在 `unmount` 中释放全部卡片状态。音乐、时钟与录音应用分别用它提供实时播放、计时与录音卡片，卡片视觉内容和控件仍由所属 App 独立控制。新增应用时应在独立目录中实现生命周期 ops，在 `app_catalog.cmake` 增加一项，并在该 App 的 `app.cmake` 中声明源文件、include、依赖服务与硬件 capability；当前产品清单决定该 App 是否参与编译、链接和资源打包。不要使用递归 glob；`tests/docs/test_app_registration.py` 会校验每条源文件都在 catalog 中，且消费方使用统一的产品展开。

页面只声明实际需要的生命周期阶段，无需为未使用阶段编写空回调。例如静态页面只需
`.mount` 和 `.unmount`；需要前台刷新时再增加 `.resume` 和 `.pause`；需要跨挂载周期保留
状态时才增加 `.start` 或 `.stop`。新应用使用 typed ops，raw handler 仅用于兼容旧页面。

页面 UI 只在 `ONMOUNT/ONUNMOUNT` 中创建和销毁，根对象必须挂到 Page Screen。LVGL timer 可在 MOUNT 创建，但新建后必须立即 pause；只有 `ONRESUME` 可激活，`ONPAUSE` 必须 pause 或 delete。事件订阅、worker 和服务会话只在 `ONRESUME/ONPAUSE` 中启停；清理失败须保留资源 handle 并允许生命周期重试。每个页面私有状态都以静态断言约束在 `APP_MANAGER_PAGE_STATE_BYTES` 内。所有产品页面使用类型化 Page ops，预警详情通过 Typed Blob 接收值复制的 alert key；新增页面沿用同一生命周期边界。

Weather 页面恢复前台时先订阅 `WEATHER_SERVICE_MSG` 再 acquire 当前不可变快照，暂停时
先退订再 release；事件只触发按 generation 重取，不复制小时、逐日或预警数组。MOUNT 只使用
被动状态构建控件，快照 acquire 属于前台资源，只能在 RESUME 或 UI 分发事件中发生，不能放在
MOUNT 调用的 render 辅助函数里。回滚和 STOP 失败路径可能绕过正常 PAUSE，因此 UNMOUNT 仍须
防御性释放保留的 lease。预警详情
从版本化 Typed Blob 的 START/NEWINTENT 参数读取 alert key，不依赖跨页面可变全局。详情页
的临时格式化缓冲位于 UI worker 任务栈。图片按语义 ID 查询 mmap 描述符，资源缺失时使用 LVGL
symbol，不在页面状态中保存文件路径或可变图片 payload。

录音应用使用 `recorder_service` 写入 16 kHz/16-bit/双声道 WAV。录音、播放、删除和
`.part` 到 `.wav` 的 finalize 均由 service worker 异步执行，页面只提交命令并读取
generation snapshot；服务不可用或 finalize 失败时页面保持可见并允许重试。文件页在独立堆缓冲
保留服务发布的最新索引（最多 32 条），行标题取该行的修改时间，点击时把完整行元数据交给
App 作用域的待处理选择（`recorder_app_select`/`copy_selection`：192 字节路径超出 88 字节
Typed Blob 载荷），随后打开详情页，不按索引重新查询。该选择在 App 停止或删除成功时清除，
MOUNT 只复制而不消费：熄屏会 PAUSE + UNMOUNT，亮屏重挂同一个 Page，详情页必须仍能解析出
原录音并继续反映播放状态。
存储或索引代次改变后列表拒绝打开该行并提示「列表已变化」，详情页隐藏播放与删除并提示
「内容已变化」，即使路径相同也不会改选替代文件。行列表由 250 ms poll timer 在回调结束后重建，
卸载时释放行元数据副本。详情页删除确认面板保留打开时的完整目标；播放中的停止后删除也沿用
这一目标。删除成功后返回播放库；删除准入后显示「删除中」，只在相同 operation_id 的非 pending
终态且 last_error 为 ESP_OK 时返回；失败显示映射后的错误原因，不以准入成功
冒充删除完成。
水平仪使用 IMU 加速度计算横纵倾角，校准读写通过 `chore_service` 的短任务完成，页面只消费结果；校准由 Apps storage helper 持久化，`apps_factory_reset_persisted_state()` 删除后重新加载为零偏移。诊断页面通过设置中的五次点击入口打开，不出现在普通应用目录。

## ESP-IDF 集成

本仓库依赖 App Manager 和 MicroTech 中间件。将相关组件目录加入项目根 `CMakeLists.txt`：

```cmake
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/layers/app_manager"
    "${CMAKE_CURRENT_LIST_DIR}/layers/middleware/components"
    "${CMAKE_CURRENT_LIST_DIR}/layers/apps"
)
```

在固件入口组件中声明 `PRIV_REQUIRES apps`，确保内置应用归档参与最终链接。工程还需提供 `app_core`、`app_theme`、`event_bus`、`chore_service`、`connectivity_manager`、`device_link_service`、`factory_reset_service`、`time_service`、`timer_service`、`power_service`、`imu_service`、`audio_service`、`sd_storage_service`、`recorder_service`、`weather_service`、`music_service`、`onboarding_service`、`nv_storage`、`freertos`、`heap`、`fatfs`、`esp_app_format`、`esp_hw_support`、`mt_log` 和 LVGL；具体依赖以根 `CMakeLists.txt` 为准。组件要求 ESP-IDF 5.1 或更高版本，并启用外部 RAM task stack 支持。

## 宿主测试

从本层目录运行：

```sh
cmake -S tests/host -B /tmp/mt-apps-host -G Ninja \
    -DAPPS_SANITIZER=none
cmake --build /tmp/mt-apps-host
ctest --test-dir /tmp/mt-apps-host --output-on-failure
```

`APPS_SANITIZER` 还支持 `address`（ASan/UBSan）和 `thread`（TSan）。当前宿主测试验证 RUN/BACK/OPEN_PAGE 请求、统一命令池准入失败、ID 值复制、completion 恰好一次、天气图标映射表覆盖全部主图与小图资源且无死资源、恢复出厂确认页的失败重试与成功防重复、level 校准 save/load 与恢复出厂清除、飞鸟物理/计分/碰撞与合成器静音/混音边界、音频流所有权与停止失败重试、飞鸟偏好与校准两键的恢复出厂清除，以及保存网络操作过滤、快照回调和取消清理；不替代 ESP32-S3 上的界面、Numeric Comparison 确认、BLE、无线和内存验证。

音频、存储和时钟 worker adapter 的故障恢复测试，以及产品页面的跨层生命周期测试位于主工程 `tests/integration/`，通过 `CROSS_LAYER_SANITIZER` 分别运行普通、ASan/UBSan 和 TSan 配置。

## 设计与修改边界

页面资源必须与 App Manager 生命周期对应，稳定后台页不得保留 LVGL 对象、timer、事件订阅或页面 worker；释放失败应上报并保留可重试状态。Wi-Fi 连接和系统 SNTP 可跨页面存在，分别由 `connectivity_manager` 和 `time_service` 所有。UI worker 只投递音频、文件和 RTC 命令并读取线程安全快照，不直接执行 PCM、文件 I/O 或 RTC I2C。遵循主工程 `doc/code-style.md`，不得修改 ESP-IDF、`managed_components/` 或中间件实现来规避本层问题。

## 许可证

本项目采用 [MIT License](LICENSE)。
