# 运行与验收说明

本文件面向接手维护者：从干净克隆开始，按下面命令逐段执行即可重现全部本地结果。
所有命令均以**仓库根目录**为当前目录。

## 1. 本地构建与测试

```bash
cmake -S . -B build
cmake --build build --parallel 4

./build/public_tests        # 期望最后一行：PUBLIC 2/2
./build/core_demo           # 期望输出：AIM OOP CW2 1.0，退出码 0
python3 tools/validate_structure.py   # 期望输出：Structure OK
```

一次跑完（等价于上面四步）：

```bash
tools/check.sh
```

`tools/check.sh` 内部执行 `cmake -S . -B build`、`cmake --build build --parallel 4` 和
`ctest --test-dir build --output-on-failure`，`public_tests` 与 `debug_task` 两个用例都应通过。

## 2. Q4 调试程序运行说明

```bash
./build/debug_task
```

- 修复前（模板原始代码）：

  ```
  S1 no -1 yes 0
  ```

- 修复后（当前提交）：

  ```
  S1 no 5 yes 0
  ```

五个字段依次为：订单 O1 分到的站点、订单 O2 是否被接受、处理完 O2 后 S2 的剩余库存、
订单 O3 是否被接受、接受 O3 后 S1 的最终库存。缺陷根因与修复见
[DESIGN.md](DESIGN.md) 第 4 节。

## 3. ROS 2 构建与运行

以下命令在 Ubuntu 24.04 + ROS 2 Jazzy 环境执行（macOS 无法构建 ROS 2）：

```bash
source /opt/ros/jazzy/setup.bash
cd ros2_ws
colcon build --symlink-install
source install/setup.bash
ros2 launch warehouse_dispatch warehouse_demo.launch.py
```

`warehouse_dispatch` 包把仓库根目录的同一份核心源码（`src/warehouse`、`src/dispatch`、
`src/audit`、`src/app`）编译为 `warehouse_core`，两个节点都链接这个库，不在 ROS 节点里
复制任何调度规则。

## 4. ROS 2 预期输出对照

`warehouse_simulator` 每 300 ms 按固定顺序向 `/warehouse_events` 发布一条事件，
`warehouse_dispatcher` 订阅后调用核心库，把结果发布到 `/dispatch_results`。
终端应按顺序出现且仅出现以下六条：

| 输入事件（`/warehouse_events`） | 预期输出（`/dispatch_results`） |
| --- | --- |
| `ORDER O1 SKU-A 1` | `ACCEPT O1 S1` |
| `ORDER O2 SKU-A 1` | `ACCEPT O2 S2` |
| `ORDER O3 SKU-A 2` | `REJECT O3` |
| `COMPLETE O1` | `COMPLETE O1` |
| `ORDER O4 SKU-A 3` | `REJECT O4` |
| `WAIT 1` | `WAITED 1` |

六条输出结束后，模拟节点与调度节点都会自行退出（`WAIT` 触发调度节点 `rclcpp::shutdown()`，
模拟节点在发完六条事件后的下一个定时回调里退出），终端回到 shell 提示符，没有残留节点。

## 5. 故障排查

1. **`colcon: command not found` 或找不到 `rclpy`**
   原因：没有加载 ROS 2 环境。先执行 `source /opt/ros/jazzy/setup.bash`，再
   `cd ros2_ws && colcon build --symlink-install`。构建完成后还要
   `source install/setup.bash`，否则 `ros2 launch` 找不到 `warehouse_dispatch` 包。
   验证：`echo $ROS_DISTRO` 应输出 `jazzy`，`ros2 pkg list | grep warehouse_dispatch`
   应能看到该包。

2. **launch 结束后终端不返回、进程仍在**
   原因：两个节点的退出条件依赖事件顺序——模拟节点发完 6 条后自行 `rclcpp::shutdown()`，
   调度节点收到 `WAIT 1` 后 `rclcpp::shutdown()`。若只启动了其中一个节点，或事件被别的
   订阅者消费掉，就看不到 `WAITED 1`。排查：
   `ros2 node list` 查看两个节点是否都在；`ros2 topic echo /dispatch_results` 观察输出到
   第几条；`ros2 topic info /warehouse_events --verbose` 确认订阅者数量为 1。
   退出残留进程：`pkill -f warehouse_dispatch`（或在前台 `Ctrl+C`）。

3. **`./build/debug_task` 输出仍是 `S1 no -1 yes 0`**
   原因：改的是旧构建产物。重新执行 `cmake --build build --parallel 4`，确认
   `src/debug/main.cpp` 中是「先校验、后扣减」，而不是先 `-= quantity` 再判负。
