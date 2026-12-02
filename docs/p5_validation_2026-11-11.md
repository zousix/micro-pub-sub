# P5验证记录：2026-11-11

## 已验证结果

真实i.MX6ULL程序发送按B槽链接的bin，STM32从已确认A版本2接收升级，逐块写入、完整校验、提交待试运行记录、发Success并收到ACK后复位。B启动并完成当前的基本健康确认。Linux进程正常退出0，最终板上运行B版本3。

永久保存的原始摘要：

- [真实Linux输出](validation/p5-2026-11-11/ota-real.log)
- [OpenOCD启动核对](validation/p5-2026-11-11/startup.txt)
- [板级核对JSON](validation/p5-2026-11-11/board-result.json)
- [A/B镜像信息](validation/p5-2026-11-11/image-info.json)
- [软件模拟输出](validation/p5-2026-11-11/software-validation.log)

日志中的取消、CRC失败和超时为软件模拟预期的负例，不是实际正常升级失败。

## 编译

- Linux本机正式`mps_linux_app`构建成功，启用`-Wall -Wextra -Wpedantic -Werror`。
- 使用Linaro ARM hard-float工具链交叉编译板端Linux程序并实际运行成功。
- STM32CubeIDE Debug最新完整构建0 errors、0 warnings；text=54700、data=128、bss=34096。实际bin包含布局对齐，文件长度54836，不能只以text+data推算文件CRC范围。
- App A/B使用各自链接地址；B由同批对象按B链接脚本重新链接。
- Bootloader完整构建成功，bin为7496字节，满足32 KiB限制。首次A描述已同步本次A文件。
- 未重跑全量CTest，不将旧Phase1/BootRecord测试结果当成本次结果。

## 镜像

| 镜像 | 起点 | bin字节数 | CRC32 | 版本用途 |
|---|---|---:|---|---|
| A | `0x08020000` | 54836 | `CA984667` | 工厂初始已确认版本2 |
| B | `0x08040000` | 54836 | `BD0D2B39` | 本次OTA版本3 |

SHA-256：

```text
App A bin   bb8ec587c5978d4842ae3e172da795c1f4bcf5bfc3417f04b7bdf45cd783e6c0
App B bin   de3a50448a6bfff48e253a13d5d55d7f495180ca3dbf0e08a3a53947abe50b88
Boot bin    f88996f9e3271b1c41bbfbe7bd68f3b6d94160ab39777ae578237b32eaf0d2e6
Linux ARM   e98b7b199db58bfdd2fda7fc8fb022a3f7302a106108fd269c8e852ec108a3a2
```

App A/B的初始栈顶均为`0x20020000`；Reset_Handler指针分别为`0x08026085`、`0x08046085`，最低位为Thumb标记。

## 软件侧验证

临时验证程序替换物理SPI、HAL Flash和记录存储，复用两端正式帧、Router、接收/发送及状态处理代码。验证程序和详细构建输出保存在本地Git忽略的`build-p5-final-20261111/validation/`，不作为仓库CI测试入口；摘要日志已归档。

- STM32：版本拒绝、陌生会话不影响活动升级、取消与重复取消、擦除/编程失败、非法连续偏移、完整CRC错误、非法向量、记录提交失败、30秒超时、链路重建清理、High队列满后状态重试不重复擦除。
- 六组双端软件配对：600字节、248字节、128 KiB正常文件；首块后取消；end时正文损坏；Ready丢失后超时清理。
- 正常及取消终态都核对最后ACK发出一次，其后不再发起新SPI事务；全部配对收尾后Linux消息池引用归零。

软件模拟不能证明真实Flash掉电行为或所有链路电气时序。

## 实机执行

1. ST-LINK确认STM32F407、Device ID 0x413、512 KiB Flash，先保存整片原始备份。
2. 烧录配套Bootloader、App A/B，读回校验；首次安装清空记录S2/S3，由Bootloader校验A并建立seq1。非目标S1、S4、S7核对未改动。
3. 初始SSH失败时查明电脑有线口NO-CARRIER、没有直连路由；网线恢复后`enp2s0=192.168.77.1/24`，SSH登录`ATK-IMX6U`成功。
4. 排查真实握手：回显未完成时，旧`session_echo_pending`分支拒绝新会话编号，导致重连卡住。修正为允许新的非零SESSION_RESET接管，保持CRC检查。重新编译、配套打包、备份及烧录后执行升级。
5. 上传ARM程序和B文件到`/tmp/mps-p5-20261111/`，运行：

```sh
./mps_linux_app --ota app_b.bin 3 2026111103
```

结果：Linux输出“固件校验及启动记录保存成功”，`OTA_EXIT_CODE=0`。

6. OpenOCD在B的`mps_transport_process`设置硬件断点，确认PC=`0x080456d8`，VTOR=`0x08040000`。移除断点并resume，板上继续运行。
7. 整片读回核对A/B镜像及记录CRC、提交标记。最终新记录：seq4、confirmed=B、pending=NONE、trial_started=false；B描述为版本3、54836字节、CRC32 `BD0D2B39`。

```text
seq1：A已确认
seq2：A已确认，B待试运行
seq3：A已确认，B已安排试运行
seq4：B已确认，无pending
```

最终整片Flash SHA-256：`b43366770ac8bac4a223501f72041c52acdcfd83567dbce65a636e1569ba7d82`。

## 本地产物和边界

- 产物目录：`build-p5-final-20261111/`；原始Flash备份为`board/before-flash.bin`，修复前后读回和详细日志也保留在该目录。二进制、Flash备份、CubeIDE环境文件不提交Git。
- 当前Linux程序已退出，无业务开机自启动；STM32运行B版本3，下一次正常升级需按A地址链接且版本高于3。
- 当前App健康确认只覆盖基本HAL/RTOS启动及Transport任务进入；不是全部业务健康检测。
- 本次真实硬件只确认正常升级链路。实机取消、所有错误注入、断电一致性、最新固件回退和长稳未在本次重复验收；早期A/B回退实验不能混写为本次结果。
- 无看门狗自动复位和固件签名；卡死需先复位才有机会执行回退。10,000帧压力测试继续按用户要求排除。
